#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "crafting/synthesis_persistence.h"
#include "data/datasets/guildleves/dataset.h"
#include "gathering/gathering_point.h"
#include "guildleve_journal.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_player.h"
#include "inventory/armoire.h"
#include "inventory/armoire_persistence.h"
#include "inventory/guildleve_items.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "inventory/repair.h"
#include "lua/activity_catalog.h"
#include "lua/gathering_catalog.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "map/map_runtime_inventory.h"
#include "map/map_runtime_movement.h"
#include "map_runtime_internal.h"
#include "map_runtime_tests_common.h"
#include "protocol/game/s2c/0x0146_inventory_set_begin.h"
#include "quest_journal.h"
#include <array>
#include <bit>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <optional>
#include <random>
#include <regex>
#include <stdexcept>
#include <tuple>

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

static const bahamut::map::CharacterItemPackage* FindCharacterPackage(
    const bahamut::map::CharacterCore& character,
    const std::uint16_t                packageId)
{
    const auto found = std::find_if(
        character.itemPackages.begin(), character.itemPackages.end(), [packageId](const bahamut::map::CharacterItemPackage& package)
        {
            return package.packageId == packageId;
        });
    return found == character.itemPackages.end() ? nullptr : &*found;
}

TEST_CASE("ItemPackageAddItem persists catalog durability modifiers", "[map][inventory][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeCharacterWithItemPackage());
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    lua.itemData = MapLuaItemEntry{ .itemId = 4030010U, .maxStack = 1U, .durability = 87840U };
    SeededMapRuntime runtime(zones, lua);
    PrimeLoggedInRuntime(runtime);
    REQUIRE(runtime.Inventory().ItemPackageAddItem(0x100U, 0x100U, kCharacterItemPackageNormal, 4030010U, 1U, 1U).Succeeded());
    const auto saved = SavedItemChangeCalls(dbInterface.db);
    REQUIRE(saved.size() == 1U);
    REQUIRE(saved.front().item.modifiers);
    CHECK(saved.front().item.modifiers->durability == 87840U);
    const auto* session = runtime.Sessions().GetSession(0x100U);
    REQUIRE(session);
    const auto* normal = FindCharacterPackage(*session->character, kCharacterItemPackageNormal);
    REQUIRE(normal);
    REQUIRE(normal->items.back().modifiers);
    CHECK(normal->items.back().modifiers->durability == 87840U);
    auto row = bahamut::db::PreparedStmt(
        "SELECT durability,spiritbind FROM item_instance_modifiers WHERE item_instance_id=?",
        saved.front().item.serverItemId);
    REQUIRE(row);
    REQUIRE(row->Next());
    CHECK(row->Get<std::uint32_t>("durability") == 87840U);
    CHECK(row->Get<std::uint16_t>("spiritbind") == 0U);
}

TEST_CASE("generic Lua EXP uncertainty preserves its live event", "[map][inventory][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character                      = MakeCharacter();
    character.parameters.mainSkillLevel = character.classLevels.thm = 1U;
    character.classExperience.thm                                   = 200U;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    SeededMapRuntime                                          runtime(zones, lua);
    runtime.SetLevelGrowth(MakeTestLevelGrowth());
    PrimeLoggedInRuntime(runtime);
    const auto start = BuildEventStartPacket(0x100U, 0x100U, kEventOwnerActorId, 0U, 0U, 2U, "talkDefault", { 0x0f });
    REQUIRE(start);
    REQUIRE(ProcessClientPacket(runtime, *start).Succeeded());
    MapLuaRuntimeAction experience;
    experience.kind               = MapLuaRuntimeActionKind::PlayerAddExp;
    experience.expAmount          = 1U;
    lua.eventUpdateRuntimeActions = { experience };
    dbInterface.db.onNextCommit([]
                                {
                                },
                                true);
    const auto update = BuildEventUpdatePacket(0x100U, 0x100U, 0U, 0U, 0U, 2U, { 0x0f });
    REQUIRE(update);
    const auto rejected = ProcessClientPacket(runtime, *update);
    CHECK_FALSE(rejected.Succeeded());
    CHECK(rejected.characterRepositoryError == CharacterRepositoryError::TransactionFailed);
    CHECK(CountOpcode(rejected.clientSends, bahamut::protocol::MapServerOpcode::EndEvent) == 0);
    auto* session = runtime.Sessions().GetSession(0x100U);
    REQUIRE(session);
    CHECK_FALSE(session->synthesisReloadPending);
    REQUIRE(session->currentEventOwner == kEventOwnerActorId);
    const auto saved = LoadCharacterCore(0x100U);
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->classExperience.thm == 201U);
    runtime.TickEventCoroutines(1U);
    session = runtime.Sessions().GetSession(0x100U);
    REQUIRE(session);
    CHECK_FALSE(session->synthesisReloadPending);
    CHECK(session->currentEventOwner == kEventOwnerActorId);
    CHECK(session->currentEventName == "talkDefault");
}

struct NormalInventoryLostSaveReplyObservation
{
    bahamut::map::EventRuntimeResult                                               result;
    bahamut::map::MapRuntimeResult                                                 pendingAtCommit;
    bahamut::map::MapRuntimeResult                                                 pendingAfter;
    bool                                                                           conflictingWritesRefused    = false;
    bool                                                                           conflictingWritesReachedSql = false;
    std::optional<std::uint32_t>                                                   quantityAtCommit;
    std::optional<std::uint32_t>                                                   savedQuantityAtCommit;
    std::uint32_t                                                                  liveQuantity           = 0;
    std::uint32_t                                                                  savedQuantity          = 0;
    std::uint64_t                                                                  serverItemId           = 0;
    std::uint64_t                                                                  registrationGeneration = 0;
    bahamut::map::AirshipInventoryStatus                                           inventoryStatus        = bahamut::map::AirshipInventoryStatus::Current;
    std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall> calls;
};

// Fixture for "normal inventory lost save reply holds until authoritative resync".
static NormalInventoryLostSaveReplyObservation RunNormalInventoryLostSaveReply()
{
    using namespace bahamut::map;
    auto character                                  = MakeCharacterWithItemPackage();
    character.playTime                              = 1;
    character.itemPackages[0].items[0].serverItemId = 0;
    character.itemPackages[0].items[0].quantity     = 9;
    character.itemPackages[0].items[0].quality      = 1;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    MapLuaItemEntry                                           item;
    item.itemId   = 6001;
    item.maxStack = 99;
    lua.itemDataEntries.push_back(item);
    SeededMapRuntime runtime(zones, lua);
    PrimeLoggedInRuntime(runtime);

    const auto sessionId = dbInterface.db.character().id;
    auto*      session   = runtime.Sessions().GetSession(sessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto* normal = FindCharacterPackage(*session->character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    REQUIRE(normal->items.size() == 1);
    REQUIRE(normal->items[0].quantity == 9);
    REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
    static_cast<void>(runtime.ProcessDrainPendingSends(sessionId));

    NormalInventoryLostSaveReplyObservation observation;
    observation.serverItemId           = normal->items[0].serverItemId;
    observation.registrationGeneration = session->registrationGeneration;
    const auto firstCall               = dbInterface.db.calls().size();
    dbInterface.db.onNextCommit([&]
                                {
                                    const auto* current = runtime.Sessions().GetSession(sessionId);
                                    if (current != nullptr && current->character.has_value())
                                    {
                                        const auto* package = FindCharacterPackage(*current->character, kCharacterItemPackageNormal);
                                        if (package != nullptr && package->items.size() == 1)
                                        {
                                            observation.quantityAtCommit = package->items[0].quantity;
                                        }
                                    }
                                    observation.pendingAtCommit = runtime.ProcessDrainPendingSends(sessionId);
                                    const auto savedCharacter   = LoadCharacterCore(sessionId);
                                    BAHAMUT_REQUIRE((savedCharacter.Succeeded() && savedCharacter.character.has_value()), "real COMMIT callback must observe savedCore inventory");
                                    const auto* saved = FindCharacterPackage(*savedCharacter.character, kCharacterItemPackageNormal);
                                    BAHAMUT_REQUIRE((saved != nullptr && saved->items.size() == 1U && saved->items[0].serverItemId == observation.serverItemId), "COMMIT callback must retain the stack identity");
                                    observation.savedQuantityAtCommit = saved->items[0].quantity;
                                },
                                true);
    observation.result = runtime.Inventory().ItemPackageAddItem(sessionId, sessionId, kCharacterItemPackageNormal, 6001, 3, 1);
    for (std::size_t index = firstCall; index < dbInterface.db.calls().size(); ++index)
    {
        observation.calls.push_back(dbInterface.db.calls()[index]);
    }

    session = runtime.Sessions().GetSession(sessionId);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    REQUIRE(session->registrationGeneration == observation.registrationGeneration);
    normal = FindCharacterPackage(*session->character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    REQUIRE(normal->items.size() == 1);
    REQUIRE(normal->items[0].serverItemId == observation.serverItemId);
    observation.liveQuantity                = normal->items[0].quantity;
    observation.inventoryStatus             = session->airshipInventoryStatus;
    const auto beforeConflicts              = dbInterface.db.calls().size();
    const auto added                        = runtime.Inventory().ItemPackageAddItem(sessionId, sessionId, kCharacterItemPackageNormal, 6001, 3, 1);
    const auto removed                      = runtime.Inventory().ItemPackageRemoveItem(sessionId, sessionId, kCharacterItemPackageNormal, 6001, 1, 1);
    observation.conflictingWritesRefused    = !added.Succeeded() && !removed.Succeeded();
    observation.conflictingWritesReachedSql = dbInterface.db.calls().size() != beforeConflicts;
    observation.pendingAfter                = runtime.ProcessDrainPendingSends(sessionId);

    const auto savedCore = LoadCharacterCore(sessionId);
    REQUIRE(savedCore.Succeeded());
    REQUIRE(savedCore.character.has_value());
    const auto* saved = FindCharacterPackage(*savedCore.character, kCharacterItemPackageNormal);
    REQUIRE(saved != nullptr);
    REQUIRE(saved->items.size() == 1);
    REQUIRE(saved->items[0].serverItemId == observation.serverItemId);
    REQUIRE(saved->items[0].quantity == 12);
    observation.savedQuantity         = saved->items[0].quantity;
    const auto operationsBeforeReload = SavedItemChangeCalls(dbInterface.db).size();
    dbInterface.db.onFailureOnce(std::string(kLockCharacterRowSql), 1U);
    runtime.TickInventoryReload();
    session = runtime.Sessions().GetSession(sessionId);
    BAHAMUT_REQUIRE((session != nullptr && session->registrationGeneration == observation.registrationGeneration), "failed read must retain the owner");
    BAHAMUT_REQUIRE((session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired && session->character->itemPackages[0].items[0].quantity == 9U), "failed fenced read must retain inventory status and old inventory");
    BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(sessionId).clientSends.empty(), "failed read must send no partial snapshot");
    runtime.TickInventoryReload();
    session = runtime.Sessions().GetSession(sessionId);
    BAHAMUT_REQUIRE((session != nullptr && session->registrationGeneration == observation.registrationGeneration), "reload must retain the registration");
    BAHAMUT_REQUIRE((session->airshipInventoryStatus == AirshipInventoryStatus::Current && session->character->itemPackages[0].items[0].quantity == 12U && session->character->itemPackages[0].items[0].serverItemId == observation.serverItemId), "reload must apply the authoritative stack once");
    const auto publication = runtime.ProcessDrainPendingSends(sessionId);
    BAHAMUT_REQUIRE((CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1U && CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1U), "reload must publish one complete snapshot");
    runtime.TickInventoryReload();
    BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(sessionId).clientSends.empty(), "terminal reload tick must publish nothing");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(dbInterface.db).size() == operationsBeforeReload, "reload must issue no inventory DML");
    const auto recoveredSaved = LoadCharacterCore(sessionId);
    BAHAMUT_REQUIRE((recoveredSaved.Succeeded() && recoveredSaved.character.has_value() && recoveredSaved.character->itemPackages[0].items[0].quantity == 12U), "saved and live quantity must agree after reload");
    return observation;
}

TEST_CASE("normal inventory lost save reply holds until authoritative resync", "[map][inventory][database][map-runtime-inventory]")
{
    const auto observed = RunNormalInventoryLostSaveReply();
    BAHAMUT_REQUIRE(!observed.result.Succeeded(), "lost acknowledgement must refuse the grant result");
    BAHAMUT_REQUIRE(observed.quantityAtCommit == 9U, "the copy must remain private through COMMIT");
    BAHAMUT_REQUIRE(observed.savedQuantityAtCommit == 12U, "real COMMIT must save the grant before its acknowledgement is lost");
    BAHAMUT_REQUIRE((observed.liveQuantity == 9U && observed.savedQuantity == 12U), "uncertainty must preserve the old projection and the saved row");
    BAHAMUT_REQUIRE(observed.inventoryStatus == bahamut::map::AirshipInventoryStatus::CacheResyncRequired, "uncertainty must hold the projection");
    BAHAMUT_REQUIRE((observed.conflictingWritesRefused && !observed.conflictingWritesReachedSql), "held normal writes must refuse before SQL");
    BAHAMUT_REQUIRE((observed.result.clientSends.empty() && observed.pendingAtCommit.clientSends.empty() && observed.pendingAfter.clientSends.empty()), "the old grant must publish no copy packets");
    BAHAMUT_REQUIRE(std::count_if(observed.calls.begin(), observed.calls.end(), [](const auto& call)
                                  {
                                      return call.query == bahamut::map::kUpdateServerItemQuantitySql;
                                  }) == 1,
                    "the lost grant must execute only one quantity update");
}

TEST_CASE("normal reload packet projection retains inventory status", "[map][inventory][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character                              = MakeCharacterWithItemPackage();
    character.itemPackages[0].items[0].quantity = 9U;
    character.itemPackages[0].items[0].quality  = 1U;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    lua.itemDataEntries = { MapLuaItemEntry{ .itemId = 6001U, .maxStack = 99U } };
    SeededMapRuntime runtime(zones, lua);
    PrimeLoggedInRuntime(runtime);
    auto* session = runtime.Sessions().GetSession(0x100U);
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "packet-failure owner must load");
    const auto generation = session->registrationGeneration;
    static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
    dbInterface.db.onNextCommit([]
                                {
                                },
                                true);
    BAHAMUT_REQUIRE(!runtime.Inventory().ItemPackageAddItem(0x100U, 0x100U, kCharacterItemPackageNormal, 6001U, 3U, 1U).Succeeded(), "packet-failure fixture must hold a real saved grant");
    const auto writes     = SavedItemChangeCalls(dbInterface.db).size();
    const auto parameters = session->character->parameters;
    const auto capacity   = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
    BAHAMUT_REQUIRE(capacity.has_value(), "Normal package must have a publication capacity");
    std::vector<bahamut::db::testing::Row> rows;
    for (std::uint64_t index = 0; index <= *capacity; ++index)
    {
        rows.push_back({ std::uint64_t{ 900000U } + index, std::uint64_t{ 6001U }, std::uint64_t{ 12U }, std::uint64_t{ 1U }, std::monostate{}, std::monostate{}, std::monostate{}, std::monostate{} });
    }
    dbInterface.db.onSelect(std::string(kGetCharacterItemPackageSql), { "item_instance_id", "item_id", "quantity", "quality", "modifierId", "catalog_durability", "bazaar_mode", "catalog_exclusive" }, std::move(rows));
    const auto recovered = runtime.Movement().EnsureAirshipRecovered(0x100U);
    BAHAMUT_REQUIRE((recovered.resultCode == AirshipSaveResult::Saved && recovered.character.has_value() && recovered.error == AirshipBookingError::ResyncRequired), "a complete fenced read must still refuse an unpublishable snapshot");
    session = runtime.Sessions().GetSession(0x100U);
    BAHAMUT_REQUIRE((session != nullptr && session->registrationGeneration == generation && session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired), "failed packet projection must retain the matching hold");
    BAHAMUT_REQUIRE((session->character->itemPackages[0].items.size() == 1U && session->character->itemPackages[0].items[0].quantity == 9U && session->character->parameters == parameters), "failed packet projection must apply neither inventory nor stats");
    BAHAMUT_REQUIRE((recovered.clientSends.empty() && runtime.ProcessDrainPendingSends(0x100U).clientSends.empty() && SavedItemChangeCalls(dbInterface.db).size() == writes), "failed publication must send no partial snapshot and repeat no DML");
}

TEST_CASE("Inventory resync removes a vacated slot before the package end", "[map][inventory][map-runtime-inventory]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    constexpr std::uint32_t actorId  = 0x100U;
    const auto              previous = MakeCharacterWithTwoNormalItems();
    auto                    current  = previous;
    ::FindCharacterItemPackage(current, kCharacterItemPackageNormal)->items.pop_back();

    std::vector<bahamut::protocol::SubPacket> sends;
    REQUIRE(BuildInventoryResync(actorId, current, previous, sends));

    const auto capacity = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
    REQUIRE(capacity.has_value());
    const auto begin   = bahamut::protocol::map::BuildInventorySetBeginPacket(actorId, *capacity, kCharacterItemPackageNormal);
    const auto removal = bahamut::protocol::map::BuildInventoryRemoveX01Packet(actorId, 1);
    REQUIRE(begin.has_value());
    REQUIRE(removal.has_value());
    const auto indexOf = [&sends](const bahamut::protocol::SubPacket& wanted)
    {
        const auto found = std::find_if(sends.begin(), sends.end(), [&wanted](const auto& packet)
                                        {
                                            return packet.payload == wanted.payload;
                                        });
        return static_cast<std::size_t>(found - sends.begin());
    };
    const auto first = indexOf(*begin);
    const auto slot  = indexOf(*removal);
    REQUIRE(first < sends.size());
    REQUIRE(slot < sends.size());
    const auto end = FindOpcodeIndex(sends, MapServerOpcode::InventorySetEnd, first);
    REQUIRE(end.has_value());
    // The remaining item's record precedes the removal, which closes the Normal package run.
    CHECK(first + 1 < slot);
    CHECK(slot + 1 == *end);
    CHECK(CountOpcode(sends, MapServerOpcode::InventoryRemoveX01) == 1);
}

TEST_CASE("normal inventory save outcomes preserve copy privacy", "[map][inventory][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    enum class Outcome
    {
        Saved,
        RolledBack,
        LostReply,
        ThrownReply
    };
    for (const auto outcome : { Outcome::Saved, Outcome::RolledBack, Outcome::LostReply, Outcome::ThrownReply })
    {
        auto character                              = MakeCharacterWithItemPackage();
        character.itemPackages[0].items[0].quantity = 9U;
        character.itemPackages[0].items[0].quality  = 1U;
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.itemDataEntries = { MapLuaItemEntry{ .itemId = 6001U, .maxStack = 99U } };
        SeededMapRuntime runtime(zones, lua);
        PrimeLoggedInRuntime(runtime);
        auto* session = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "normal owner must be admitted");
        const auto generation = session->registrationGeneration;
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
        bool privateAtCommit = false;
        if (outcome == Outcome::RolledBack)
        {
            dbInterface.db.onFailureOnce(std::string(kUpdateServerItemQuantitySql), 1U);
        }
        else
        {
            dbInterface.db.onNextCommit([&]
                                        {
                                            const auto* live = runtime.Sessions().GetSession(0x100U);
                                            privateAtCommit  = live->character->itemPackages[0].items[0].quantity == 9U &&
                                                               runtime.ProcessDrainPendingSends(0x100U).clientSends.empty();
                                            if (outcome == Outcome::ThrownReply)
                                            {
                                                throw std::runtime_error("normal save reply lost");
                                            }
                                        },
                                        outcome == Outcome::LostReply);
        }
        const auto result = runtime.Inventory().ItemPackageAddItem(0x100U, 0x100U, kCharacterItemPackageNormal, 6001U, 3U, 1U);
        session           = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((session != nullptr && session->registrationGeneration == generation), "same-generation control must retain its owner");
        const bool wasSaved  = outcome == Outcome::Saved;
        const bool uncertain = outcome == Outcome::LostReply || outcome == Outcome::ThrownReply;
        BAHAMUT_REQUIRE(result.Succeeded() == wasSaved, "only an acknowledged save must succeed");
        BAHAMUT_REQUIRE((outcome == Outcome::RolledBack || privateAtCommit), "every COMMIT must see private copy state");
        BAHAMUT_REQUIRE(session->character->itemPackages[0].items[0].quantity == (wasSaved ? 12U : 9U), "only a save must apply the copy");
        BAHAMUT_REQUIRE((session->airshipInventoryStatus == (uncertain ? AirshipInventoryStatus::CacheResyncRequired : AirshipInventoryStatus::Current)), "only uncertainty must hold inventory status");
        BAHAMUT_REQUIRE(result.clientSends.empty() != wasSaved, "only a save must publish the pending delta");
        const auto saved = LoadCharacterCore(0x100U);
        BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "saved inventory must load");
        BAHAMUT_REQUIRE(saved.character->itemPackages[0].items[0].quantity == (outcome == Outcome::RolledBack ? 9U : 12U), "rollback and uncertain save must have distinct rows");
    }
}

TEST_CASE("normal inventory owner loss rejects acknowledged and lost save reply", "[map][inventory][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (const auto [erase, lostReply] : { std::pair{ false, false }, std::pair{ true, false }, std::pair{ false, true }, std::pair{ true, true } })
    {
        auto character                              = MakeCharacterWithItemPackage();
        character.itemPackages[0].items[0].quality  = 1U;
        character.itemPackages[0].items[0].quantity = 9U;
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.itemDataEntries = { MapLuaItemEntry{ .itemId = 6001U, .maxStack = 99U } };
        SeededMapRuntime runtime(zones, lua);
        PrimeLoggedInRuntime(runtime);
        auto* old = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((old != nullptr && old->character.has_value()), "normal owner must exist");
        const auto generation = old->registrationGeneration;
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
        dbInterface.db.onNextCommit([&]
                                    {
                                        if (erase)
                                        {
                                            bahamut::ipc::SessionEnd end;
                                            end.sessionId                   = 0x100U;
                                            end.worldRegistrationGeneration = old->worldRegistrationGeneration;
                                            BAHAMUT_REQUIRE(runtime.Sessions().ApplySessionEnd(end).Succeeded(), "old registration must end");
                                        }
                                        else
                                        {
                                            BAHAMUT_REQUIRE(runtime.ProcessSessionBegin({ 0x100U, true }).Succeeded(), "replacement must load saved rows");
                                            auto* replacement = runtime.Sessions().GetSession(0x100U);
                                            BAHAMUT_REQUIRE((replacement == old && replacement->registrationGeneration != generation), "replacement must reuse the address with a new generation");
                                            BAHAMUT_REQUIRE(replacement->character->itemPackages[0].items[0].quantity == 12U, "fresh admission must observe the saved grant");
                                            replacement->character->parameters.hp                     = 73U;
                                            replacement->character->itemPackages[0].items[0].quantity = 41U;
                                            static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
                                        }
                                    },
                                    lostReply);
        const auto result = runtime.Inventory().ItemPackageAddItem(0x100U, 0x100U, kCharacterItemPackageNormal, 6001U, 3U, 1U);
        BAHAMUT_REQUIRE((!result.Succeeded() && result.clientSends.empty()), "old inventory must not publish");
        const auto saved = LoadCharacterCore(0x100U);
        BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value() && saved.character->itemPackages[0].items[0].quantity == 12U), "owner loss must follow a real saved grant");
        const auto* replacement = runtime.Sessions().GetSession(0x100U);
        if (erase)
        {
            BAHAMUT_REQUIRE(replacement == nullptr, "removed owner must remain absent");
        }
        else
        {
            BAHAMUT_REQUIRE((replacement != nullptr && replacement->registrationGeneration != generation), "replacement identity must survive");
            BAHAMUT_REQUIRE((replacement->character->parameters.hp == 73U && replacement->character->itemPackages[0].items[0].quantity == 41U), "old copy must not overwrite replacement state");
            BAHAMUT_REQUIRE(replacement->airshipInventoryStatus == AirshipInventoryStatus::Current, "old uncertainty must not hold a replacement");
            BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x100U).clientSends.empty(), "replacement must receive no old publication");
        }
    }
}

TEST_CASE("normal add batch resync preserves allocated instances", "[map][inventory][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (const bool lostReply : { false, true })
    {
        auto  character                                                             = MakeCharacterWithItemPackage();
        auto& modifiers                                                             = character.itemPackages[0].items[0].modifiers.emplace();
        modifiers.durability                                                        = 876U;
        modifiers.mainQuality                                                       = 2U;
        modifiers.subQuality                                                        = { 1U, 2U, 3U };
        modifiers.param1                                                            = 123U;
        modifiers.param2                                                            = 456U;
        modifiers.param3                                                            = 789U;
        modifiers.spiritbind                                                        = 321U;
        modifiers.materia                                                           = { 11U, 12U, 13U, 14U, 15U };
        const auto                                                originalModifiers = modifiers;
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        lua.itemDataEntries   = {
            MapLuaItemEntry{ .itemId = 7001U, .maxStack = 1U, .durability = 2400U },
            MapLuaItemEntry{ .itemId = 7002U, .maxStack = 1U, .durability = 3600U }
        };
        MapLuaRuntimeAction batch;
        batch.kind            = MapLuaRuntimeActionKind::ItemPackageAddItems;
        batch.itemPackageId   = kCharacterItemPackageNormal;
        batch.batchItemIds    = { 7001U, 7002U };
        batch.batchQuantities = { 1U, 1U };
        batch.batchQualities  = { 2U, 1U };
        lua.runtimeActions    = { batch };
        SeededMapRuntime runtime(zones, lua);
        auto             begin = runtime.ProcessSessionBegin({ 0x100U, true });
        BAHAMUT_REQUIRE(begin.Succeeded(), "batch owner must be admitted before fault setup");
        auto* session = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "batch owner must have inventory");
        const auto          generation                     = session->registrationGeneration;
        const auto          initialSize                    = session->character->itemPackages[0].items.size();
        const std::uint64_t floor                          = session->character->nextGeneratedServerItemIdFloor + 0x100000000ULL;
        session->character->nextGeneratedServerItemIdFloor = floor;
        bool privateAtCommit                               = false;
        dbInterface.db.onNextRealQuery(std::string(kInsertServerItemSql), [&]
                                       {
                                           dbInterface.db.onNextCommit([&]
                                                                       {
                                                                           const auto* live = runtime.Sessions().GetSession(0x100U);
                                                                           privateAtCommit  = live->character->itemPackages[0].items.size() == initialSize &&
                                                                                              live->character->nextGeneratedServerItemIdFloor == floor;
                                                                       },
                                                                       lostReply);
                                       });
        const auto login = BuildLanguageCodePacket(0x100U, 1U);
        BAHAMUT_REQUIRE(login.has_value(), "batch login packet must build");
        const auto bytes = MakeStream({ *login });
        BAHAMUT_REQUIRE(bytes.has_value(), "batch login stream must build");
        const auto result  = RunControlThenClientStream(runtime, std::move(begin), *bytes);
        const auto inserts = dbInterface.db.callsMatching(kInsertServerItemSql);
        BAHAMUT_REQUIRE(inserts.size() == 2U, "one all-fit batch must insert both instances once");
        const auto firstId  = ParamAs<std::uint64_t>(inserts[0].params.at(0));
        const auto secondId = ParamAs<std::uint64_t>(inserts[1].params.at(0));
        dbInterface.db.TrackServerItemIdForCleanup(0x100U, firstId);
        dbInterface.db.TrackServerItemIdForCleanup(0x100U, secondId);
        BAHAMUT_REQUIRE((firstId >= floor && secondId > firstId), "generated identities must retain their full width");
        BAHAMUT_REQUIRE(privateAtCommit, "batch copy and floor must stay private until save resolution");
        BAHAMUT_REQUIRE(result.Succeeded() != lostReply, "batch success must require an acknowledged save");
        session = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((session != nullptr && session->registrationGeneration == generation), "batch must keep the same owner");
        BAHAMUT_REQUIRE(session->character->nextGeneratedServerItemIdFloor > secondId, "uncertainty must reserve every allocated identity");
        BAHAMUT_REQUIRE(session->character->itemPackages[0].items.size() == initialSize + (lostReply ? 0U : 2U), "uncertain batch must not apply any instance");
        BAHAMUT_REQUIRE(session->airshipInventoryStatus == (lostReply ? AirshipInventoryStatus::CacheResyncRequired : AirshipInventoryStatus::Current), "uncertain batch must hold normal writes");
        const auto saved = LoadCharacterCore(0x100U);
        BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "saved batch must load");
        const auto* normal = FindCharacterPackage(*saved.character, kCharacterItemPackageNormal);
        BAHAMUT_REQUIRE((normal != nullptr && normal->items.size() == initialSize + 2U), "saved batch must contain both instances");
        BAHAMUT_REQUIRE(normal->items[0].modifiers.has_value(), "batch must retain existing raw modifiers");
        const auto& retained = *normal->items[0].modifiers;
        BAHAMUT_REQUIRE((retained.durability == originalModifiers.durability && retained.mainQuality == originalModifiers.mainQuality && retained.subQuality == originalModifiers.subQuality && retained.param1 == originalModifiers.param1 && retained.param2 == originalModifiers.param2 && retained.param3 == originalModifiers.param3 && retained.spiritbind == originalModifiers.spiritbind && retained.materia == originalModifiers.materia), "batch must preserve every raw modifier field");
        const auto& first  = normal->items[initialSize];
        const auto& second = normal->items[initialSize + 1U];
        BAHAMUT_REQUIRE((first.serverItemId == firstId && second.serverItemId == secondId && first.quality == 2U && second.quality == 1U), "saved identity and quality must match the single pending batch");
        BAHAMUT_REQUIRE((first.modifiers.has_value() && second.modifiers.has_value() && first.modifiers->durability == 2400U && second.modifiers->durability == 3600U), "saved raw wear modifiers must match catalog metadata");
        if (lostReply)
        {
            const auto before = dbInterface.db.calls().size();
            BAHAMUT_REQUIRE(!runtime.Inventory().ItemPackageAddItem(0x100U, 0x100U, kCharacterItemPackageNormal, 7001U, 1U, 1U).Succeeded(), "held batch must refuse another allocation");
            BAHAMUT_REQUIRE(dbInterface.db.calls().size() == before, "held allocation must not reach SQL");
            const auto reserved         = session->character->nextGeneratedServerItemIdFloor;
            const auto operationsBefore = SavedItemChangeCalls(dbInterface.db).size();
            static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
            runtime.TickInventoryReload();
            session = runtime.Sessions().GetSession(0x100U);
            BAHAMUT_REQUIRE((session != nullptr && session->registrationGeneration == generation && session->airshipInventoryStatus == AirshipInventoryStatus::Current), "batch reload must release only the same owner");
            const auto* recovered = FindCharacterPackage(*session->character, kCharacterItemPackageNormal);
            BAHAMUT_REQUIRE((recovered != nullptr && recovered->items.size() == initialSize + 2U), "batch reload must install every saved instance");
            BAHAMUT_REQUIRE((recovered->items[initialSize].serverItemId == firstId && recovered->items[initialSize + 1U].serverItemId == secondId && recovered->items[initialSize].quality == first.quality && recovered->items[initialSize + 1U].quality == second.quality), "reload must preserve allocated IDs and quality");
            const auto& recoveredModifiers = *recovered->items[0].modifiers;
            BAHAMUT_REQUIRE((recoveredModifiers.durability == retained.durability && recoveredModifiers.mainQuality == retained.mainQuality && recoveredModifiers.subQuality == retained.subQuality && recoveredModifiers.param1 == retained.param1 && recoveredModifiers.param2 == retained.param2 && recoveredModifiers.param3 == retained.param3 && recoveredModifiers.spiritbind == retained.spiritbind && recoveredModifiers.materia == retained.materia), "reload must preserve all retained raw modifiers");
            BAHAMUT_REQUIRE((recovered->items[initialSize].modifiers->durability == 2400U && recovered->items[initialSize + 1U].modifiers->durability == 3600U && session->character->nextGeneratedServerItemIdFloor >= reserved), "reload must preserve new modifiers and the reserved floor");
            const auto publication = runtime.ProcessDrainPendingSends(0x100U);
            BAHAMUT_REQUIRE((CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1U && CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1U), "batch reload must publish once");
            runtime.TickInventoryReload();
            BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x100U).clientSends.empty(), "terminal batch reload must publish nothing");
            BAHAMUT_REQUIRE((SavedItemChangeCalls(dbInterface.db).size() == operationsBefore && dbInterface.db.callsMatching(kInsertServerItemSql).size() == 2U), "batch reload must not insert again");
        }
        else
        {
            const auto before = dbInterface.db.calls().size();
            BAHAMUT_REQUIRE(runtime.Inventory().ItemPackageRemoveItem(0x100U, 0x100U, kCharacterItemPackageNormal, 7999U, 1U, 1U).Succeeded(), "permissive missing removal must remain a no-op success");
            BAHAMUT_REQUIRE(dbInterface.db.calls().size() == before, "no-op removal must require no transaction");
        }
    }
    for (const bool full : { false, true })
    {
        auto  character = MakeCharacterWithItemPackage();
        auto& normal    = character.itemPackages[0];
        normal.items.push_back({ 5002U, 7001U, 1U, 1U, std::nullopt, std::nullopt });
        if (full)
        {
            while (normal.items.size() < 199U)
            {
                const auto index = static_cast<std::uint32_t>(normal.items.size());
                normal.items.push_back({ 5002U + index, 8000U + index, 1U, 1U, std::nullopt, std::nullopt });
            }
        }
        const auto                                                size = normal.items.size();
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        MapLuaItemEntry rare;
        rare.itemId         = 7001U;
        rare.maxStack       = 1U;
        rare.isRare         = true;
        lua.itemDataEntries = { rare, MapLuaItemEntry{ .itemId = 7002U, .maxStack = 1U }, MapLuaItemEntry{ .itemId = 7003U, .maxStack = 1U } };
        MapLuaRuntimeAction batch;
        batch.kind            = MapLuaRuntimeActionKind::ItemPackageAddItems;
        batch.itemPackageId   = kCharacterItemPackageNormal;
        batch.batchItemIds    = { 7002U, full ? 7003U : 7001U };
        batch.batchQuantities = { 1U, 1U };
        batch.batchQualities  = { 1U, 1U };
        lua.runtimeActions    = { batch };
        SeededMapRuntime runtime(zones, lua);
        auto             begin = runtime.ProcessSessionBegin({ 0x100U, true });
        BAHAMUT_REQUIRE(begin.Succeeded(), "refused batch owner must load");
        auto*      session = runtime.Sessions().GetSession(0x100U);
        const auto floor   = session->character->nextGeneratedServerItemIdFloor;
        const auto login   = BuildLanguageCodePacket(0x100U, 1U);
        BAHAMUT_REQUIRE(login.has_value(), "refused batch login must build");
        const auto bytes = MakeStream({ *login });
        BAHAMUT_REQUIRE(bytes.has_value(), "refused batch stream must build");
        BAHAMUT_REQUIRE(!RunControlThenClientStream(runtime, std::move(begin), *bytes).Succeeded(), "capacity and unique refusal must reject the entire batch");
        BAHAMUT_REQUIRE((session->character->itemPackages[0].items.size() == size && session->character->nextGeneratedServerItemIdFloor == floor), "refused batch must preserve inventory and allocation floor");
        BAHAMUT_REQUIRE(SavedItemChangeCalls(dbInterface.db).empty(), "refused batch must persist no partial copy");
        BAHAMUT_REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current, "validation refusal must retain current inventory status");
    }
}

TEST_CASE("normal slot and wear reload preserve item identity", "[map][inventory][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (const bool wear : { false, true })
    {
        auto character                      = MakeCharacterWithItemPackage();
        character.parameters.mainSkill      = bahamut::ClassId::Gla;
        character.parameters.mainSkillLevel = character.classLevels.gla = 20U;
        character.currentJob                                            = bahamut::kNoClassId;
        if (wear)
        {
            character.parameters.mainSkill = bahamut::ClassId::Crp;
            character.classLevels.crp      = 20U;
        }
        auto& normal = character.itemPackages[0];
        normal.items = { { 8101U, 4030010U, 1U, 1U }, { 8102U, 4030010U, 1U, 2U } };
        for (auto& item : normal.items)
        {
            item.modifiers.emplace();
            item.modifiers->durability  = 1000U;
            item.modifiers->mainQuality = 2U;
            item.modifiers->subQuality  = { 1U, 2U, 3U };
            item.modifiers->param1      = 123U;
            item.modifiers->param2      = 456U;
            item.modifiers->param3      = 789U;
            item.modifiers->spiritbind  = 321U;
            item.modifiers->materia     = { 11U, 12U, 13U, 14U, 15U };
        }
        const auto modifiers              = *normal.items[1].modifiers;
        character.activeEquipment.entries = { { 0U, 8101U, 4030010U, 0U }, { 1U, 8102U, 4030010U, 1U } };
        if (wear)
        {
            character.activeEquipment.entries[0].equipSlot = 8U;
            character.activeEquipment.entries[1].equipSlot = 0U;
        }
        else
        {
            // Only the pack slot unlinks on full removal, so the unlink case uses it.
            character.activeEquipment.entries[0].equipSlot = 5U;
        }
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.itemData = MapLuaItemEntry{ .itemId = 4030010U, .maxStack = 1U, .durability = 2405U };
        SeededMapRuntime runtime(zones, lua);
        PrimeLoggedInRuntime(runtime);
        auto* session = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "slot and wear owner must load");
        session->SetHp(session->HpMax());
        const auto survivorId = session->character->itemPackages[0].items[1].serverItemId;
        if (wear)
        {
            MapLuaRecipeEntry recipe;
            recipe.id             = 1U;
            recipe.resultItemId   = 7001U;
            recipe.resultQuantity = 1U;
            recipe.job            = "CRP";
            auto transaction      = crafting::SynthesisTransaction::Begin(*session->character, recipe, {}, 0U, true);
            BAHAMUT_REQUIRE(transaction.has_value(), "wear fixture must claim the equipped tool");
            session->synthesisTransaction = MapSynthesisTransaction{ std::move(*transaction), session->registrationGeneration, 0U, 2U, "commandForced" };
            BAHAMUT_REQUIRE(session->synthesisTransaction->transaction.ClaimsItem(survivorId), "equipped tool must retain its claim before wear");
        }
        const auto generation                              = session->registrationGeneration;
        const auto reserved                                = session->character->nextGeneratedServerItemIdFloor + 0x100000000ULL;
        session->character->nextGeneratedServerItemIdFloor = reserved;
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        if (wear)
        {
            BAHAMUT_REQUIRE(runtime.DamagePlayer(0x100U, 0x200U, 65535U, 1000U).Succeeded(), "real KO must consume uncertain wear failure");
        }
        else
        {
            const auto removed = runtime.Inventory().ItemPackageRemoveItemAtSlot(0x100U, 0x100U, kCharacterItemPackageNormal, 0U, 1U);
            BAHAMUT_REQUIRE((!removed.Succeeded() && removed.clientSends.empty()), "lost slot removal must not expose its copy");
        }
        BAHAMUT_REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired, "consumed wear and removal must both hold reload");
        BAHAMUT_REQUIRE((session->character->itemPackages[0].items.size() == 2U && session->character->itemPackages[0].items[0].modifiers->durability == 1000U), "uncertain operation must leave the old instances private");
        BAHAMUT_REQUIRE(session->character->activeEquipment.entries.size() == 2U, "uncertain removal must keep copy equipment private");
        const auto operationsBefore = SavedItemChangeCalls(dbInterface.db).size();
        const auto wearWritesBefore = dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size();
        const auto saved            = LoadCharacterCore(0x100U);
        BAHAMUT_REQUIRE((saved.Succeeded() && saved.character.has_value()), "authoritative slot and wear rows must load");
        const auto* stored = FindCharacterPackage(*saved.character, kCharacterItemPackageNormal);
        BAHAMUT_REQUIRE((stored != nullptr && stored->items.size() == (wear ? 2U : 1U)), "saved compaction must contain exactly the surviving instances");
        BAHAMUT_REQUIRE(saved.character->activeEquipment.entries.size() == (wear ? 2U : 1U), "authoritative rows must unlink fully removed equipment before reload");
        const auto unlinksBefore = dbInterface.db.callsMatching(kUnlinkCharacterInventoryEquipmentSql).size();
        BAHAMUT_REQUIRE(unlinksBefore == (wear ? 0U : 1U), "only full instance removal must issue equipment unlink SQL");
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100U));
        runtime.TickInventoryReload();
        session = runtime.Sessions().GetSession(0x100U);
        BAHAMUT_REQUIRE((session != nullptr && session->registrationGeneration == generation && session->airshipInventoryStatus == AirshipInventoryStatus::Current), "identity reload must release only its registration");
        const auto* recovered = FindCharacterPackage(*session->character, kCharacterItemPackageNormal);
        BAHAMUT_REQUIRE((recovered != nullptr && recovered->items.size() == stored->items.size()), "reload must apply saved compaction");
        const auto& survivor = recovered->items[wear ? 1U : 0U];
        BAHAMUT_REQUIRE((survivor.serverItemId == survivorId && survivor.quality == 2U && survivor.quantity == 1U && survivor.modifiers.has_value()), "old slot must not be removed again after compaction");
        const auto& actual = *survivor.modifiers;
        BAHAMUT_REQUIRE((actual.durability == 1000U && actual.spiritbind == modifiers.spiritbind && actual.mainQuality == modifiers.mainQuality && actual.subQuality == modifiers.subQuality && actual.param1 == modifiers.param1 && actual.param2 == modifiers.param2 && actual.param3 == modifiers.param3 && actual.materia == modifiers.materia), "reload must preserve raw modifiers and skip claimed equipment");
        if (wear)
        {
            BAHAMUT_REQUIRE(recovered->items[0].modifiers->durability == 879U, "unclaimed equipped instance must apply one saved wear debit");
        }
        BAHAMUT_REQUIRE(session->character->nextGeneratedServerItemIdFloor >= reserved, "reload must retain the full-width reserved ID floor");
        const auto& equipment = session->character->activeEquipment.entries;
        BAHAMUT_REQUIRE(equipment.size() == (wear ? 2U : 1U), "reload must preserve saved equipment unlinking");
        const auto equipped = std::ranges::find(equipment, survivorId, &CharacterEquipmentEntry::serverItemId);
        BAHAMUT_REQUIRE((equipped != equipment.end() && equipped->normalItemIndex == (wear ? 1U : 0U)), "equipment must resolve the compacted instance index");
        const auto publication = runtime.ProcessDrainPendingSends(0x100U);
        BAHAMUT_REQUIRE((CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1U && CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1U), "identity reload must publish one complete snapshot");
        if (!wear)
        {
            BAHAMUT_REQUIRE(std::any_of(publication.clientSends.begin(), publication.clientSends.end(), [](const auto& packet)
                                        {
                                            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryRemoveX01) && ReadUInt16At(packet.payload, 0U) == 5U;
                                        }),
                            "reload must publish the removed equipment slot");
        }
        runtime.TickInventoryReload();
        BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x100U).clientSends.empty(), "terminal identity reload must publish nothing");
        BAHAMUT_REQUIRE((SavedItemChangeCalls(dbInterface.db).size() == operationsBefore && dbInterface.db.callsMatching(kUpdateItemDurabilitySql).size() == wearWritesBefore), "reload must not remove a compacted occupant or wear twice");
        BAHAMUT_REQUIRE(dbInterface.db.callsMatching(kUnlinkCharacterInventoryEquipmentSql).size() == unlinksBefore, "reload must not repeat equipment unlink SQL");
    }
}

static bahamut::map::CharacterCore MakeCharacterWithStatusEffects()
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.statusEffects.push_back({ 223129, 30, 42, 3000, 2, 7 });
    character.statusEffects.push_back({ 223140, 45, 84, 1500, 1, 3 });
    return character;
}

TEST_CASE("Armoire planner rejects each invalid store and retrieve rule with its reason", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;

    struct Rule
    {
        const char*   name;
        bool          retrieve;
        std::uint32_t id;
        unsigned      copies;
        std::uint32_t condition;
        bool          equipped;
        bool          busy;
        bool          entitled;
        ArmoireReason reason;
        std::uint64_t serverId = 7000;
        std::uint32_t quantity = 1;
    };

    const std::array rules = {
        Rule{ "unknown store", false, 1, 1, 1000, false, false, false, ArmoireReason::InvalidInput },
        Rule{ "unknown retrieve", true, 1, 0, 1000, false, false, true, ArmoireReason::InvalidInput },
        Rule{ "not owned", false, 8013501, 0, 1000, false, false, false, ArmoireReason::NotOwned },
        Rule{ "ambiguous", false, 8013501, 2, 1000, false, false, false, ArmoireReason::AmbiguousInstance },
        Rule{ "equipped", false, 8013501, 1, 1000, true, false, false, ArmoireReason::Equipped },
        Rule{ "busy", false, 8013501, 1, 1000, false, true, false, ArmoireReason::Busy },
        Rule{ "zero instance", false, 8013501, 1, 1000, false, false, false, ArmoireReason::InvalidInput, 0 },
        Rule{ "invalid stack", false, 8013501, 1, 1000, false, false, false, ArmoireReason::InvalidInput, 7000, 2 },
        Rule{ "low condition", false, 8013501, 1, 999, false, false, false, ArmoireReason::Condition },
        Rule{ "overfull condition", false, 8013501, 1, 1001, false, false, false, ArmoireReason::Condition },
        Rule{ "already stored", false, 8013501, 1, 1000, false, false, true, ArmoireReason::AlreadyStored },
        Rule{ "not stored", true, 8013501, 0, 1000, false, false, false, ArmoireReason::NotStored },
        Rule{ "rare", true, 8013501, 1, 1000, true, false, true, ArmoireReason::AlreadyHasUnique },
        Rule{ "full", true, 8013501, 200, 1000, false, false, true, ArmoireReason::Full },
    };
    const auto snapshot = [](const CharacterCore& character)
    {
        std::vector<std::vector<std::uint64_t>> image{ { character.nextGeneratedServerItemIdFloor, bahamut::ClassIdValue(character.activeEquipment.classId) } };
        for (const CharacterItemPackage& package : character.itemPackages)
        {
            image.push_back({ package.packageId, package.items.size() });
            for (const CharacterInventoryItem& item : package.items)
            {
                const CharacterItemModifiers m = item.modifiers.value_or(CharacterItemModifiers{});
                const CharacterItemDealing   d = item.dealing.value_or(CharacterItemDealing{});
                image.push_back({ item.serverItemId, item.itemId, item.quantity, item.quality, item.modifiers.has_value(), m.durability, m.mainQuality, m.subQuality[0], m.subQuality[1], m.subQuality[2], m.param1, m.param2, m.param3, m.spiritbind, m.materia[0], m.materia[1], m.materia[2], m.materia[3], m.materia[4], item.dealing.has_value(), d.dealingValue, d.dealingMode, d.dealingAttached1, d.dealingAttached2, d.dealingAttached3, d.dealingTag, d.bazaarMode });
            }
        }
        for (const CharacterEquipmentEntry& entry : character.activeEquipment.entries)
        {
            image.push_back({ entry.equipSlot, entry.serverItemId, entry.itemId, entry.normalItemIndex.has_value(), entry.normalItemIndex.value_or(0) });
        }
        return image;
    };
    for (const Rule& rule : rules)
    {
        INFO(rule.name);
        CharacterCore live = MakeCharacter();
        live.itemPackages  = { { kCharacterItemPackageNormal, {} }, { kCharacterItemPackageBazaar, { { 8000, rule.id, 1, 1 } } } };
        for (unsigned i = 0; i < rule.copies; ++i)
        {
            CharacterInventoryItem item{ rule.serverId + i, rule.copies == 200 ? 6001U : rule.id, rule.quantity, 3 };
            item.modifiers = CharacterItemModifiers{ rule.condition };
            if (rule.busy)
            {
                item.dealing = CharacterItemDealing{};
            }
            live.itemPackages[0].items.push_back(item);
        }
        if (rule.equipped)
        {
            live.activeEquipment.entries.push_back({ 1, 7000, rule.id, 0 });
        }
        ArmoireState stored;
        if (rule.entitled)
        {
            stored.storedIds.insert(rule.id);
        }
        const auto               before       = snapshot(live);
        const auto               storedBefore = stored.storedIds;
        const ArmoireCatalogItem catalog{ 1, 1000, true, false };
        const ArmoirePlan        result = rule.retrieve ? PlanArmoireRetrieve(live, stored, rule.id, catalog)
                                                        : PlanArmoireStore(live, stored, rule.id, catalog);
        REQUIRE(result.reason == rule.reason);
        REQUIRE(!result.planned);
        REQUIRE(result.changes.empty());
        REQUIRE(snapshot(live) == before);
        REQUIRE(stored.storedIds == storedBefore);
        REQUIRE(snapshot(result.after) == before);
        REQUIRE(result.storedAfter.storedIds == storedBefore);
    }
}

TEST_CASE("Armoire planner stores each accepted item shape by removing it and recording its id", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;

    struct Accepted
    {
        const char*                           name;
        std::uint32_t                         maximum;
        std::optional<CharacterItemModifiers> modifiers;
        std::uint32_t                         id = 8013501;
    };

    const std::array cases = {
        Accepted{ "full condition", 1000, CharacterItemModifiers{ 1000 } },
        Accepted{ "positive spiritbond", 1000, CharacterItemModifiers{ 1000, 0, {}, 0, 0, 0, 42 } },
        Accepted{ "conditionless", 0, CharacterItemModifiers{ 1 }, 8032401 },
        Accepted{ "missing modifier fallback", 1000, std::nullopt },
    };
    for (const Accepted& row : cases)
    {
        INFO(row.name);
        CharacterCore live     = MakeCharacter();
        live.itemPackages      = { { kCharacterItemPackageNormal, { { 7000, row.id, 1, 3, row.modifiers } } } };
        const ArmoirePlan plan = PlanArmoireStore(live, {}, row.id, { 1, row.maximum, true, false });
        REQUIRE(plan.planned);
        REQUIRE(plan.after.itemPackages[0].items.empty());
        REQUIRE(plan.storedAfter.storedIds == std::set<std::uint32_t>{ row.id });
    }
}

TEST_CASE("Armoire planner retrieves a fresh instance after resolving the replacement at the call", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;
    INFO("resolve the replacement at the call, then reclaim a fresh instance");
    CharacterCore live = MakeCharacter();
    live.itemPackages  = { { kCharacterItemPackageNormal, { { 6000, 6001, 1, 1 }, { 7000, 8013501, 1, 3 } } } };
    const ArmoireCatalogItem catalog{ 1, 1000, true, false };
    static_cast<void>(PlanArmoireStore(live, {}, 8013501, catalog));
    live.itemPackages[0].items[1].serverItemId = 9000;
    live.itemPackages[0].items[1].modifiers    = CharacterItemModifiers{ 1000, 7, { 1, 2, 3 }, 4, 5, 6, 42, { 1, 2, 3, 4, 5 } };
    const ArmoirePlan stored                   = PlanArmoireStore(live, {}, 8013501, catalog);
    REQUIRE(stored.planned);
    REQUIRE(stored.changes.size() == 1);
    const ItemChange& removed = stored.changes[0];
    REQUIRE(removed.kind == ItemChangeKind::RemoveItem);
    REQUIRE(removed.item.serverItemId == 9000);
    REQUIRE(removed.slot == 1);
    REQUIRE(removed.item.quality == 3);
    REQUIRE(removed.expectedQuantity == 1);
    REQUIRE(removed.guardItemIdentity);
    REQUIRE(removed.unlinkEquipmentReferences);
    const ArmoirePlan retrieved = PlanArmoireRetrieve(stored.after, stored.storedAfter, 8013501, catalog);
    REQUIRE(retrieved.planned);
    REQUIRE(retrieved.storedAfter.storedIds.empty());
    REQUIRE(retrieved.after.itemPackages[0].items.size() == 2);
    const CharacterInventoryItem& output = retrieved.after.itemPackages[0].items[1];
    REQUIRE(output.serverItemId == 9001);
    REQUIRE(retrieved.generatedServerItemId == output.serverItemId);
    REQUIRE(retrieved.nextItemIdFloor == 9002);
    REQUIRE(output.itemId == 8013501);
    REQUIRE(output.quantity == 1);
    REQUIRE(output.quality == 1);
    REQUIRE(output.modifiers.has_value());
    REQUIRE(output.modifiers->durability == 1000);
    REQUIRE(output.modifiers->spiritbind == 0);
    const CharacterItemModifiers& m                     = *output.modifiers;
    const bool                    otherModifiersAreZero = m.mainQuality == 0 && m.subQuality == std::array<std::uint8_t, 3>{} &&
                                                          m.param1 == 0 && m.param2 == 0 && m.param3 == 0 && m.materia == std::array<std::uint16_t, 5>{};
    REQUIRE(otherModifiersAreZero);
    REQUIRE(!output.dealing.has_value());
}

static constexpr bahamut::map::ArmoireCatalogItem kSettlementCatalog{ 1, 13900, true, true };

static bahamut::map::CharacterCore MakeArmoireSettlementCharacter()
{
    using namespace bahamut::map;
    CharacterCore character = MakeCharacter();
    character.itemPackages  = { { kCharacterItemPackageNormal,
                                  { { 7000, 8013501, 1, 3, CharacterItemModifiers{ 13900, 7, { 1, 2, 3 }, 4, 5, 6, 42 } },
                                    { 7001, 8032401, 1, 1 } } } };
    return character;
}

static const std::string kArmoireTestRawSql =
    "SELECT " + std::string(bahamut::map::kRawItemProjection) + " FROM item_instances AS item" +
    std::string(bahamut::map::kRawItemJoins) + "WHERE item.id = ?";

static std::vector<std::vector<std::string>> ReadArmoireTestRows(const std::string& sql, std::uint64_t id)
{
    auto rows = bahamut::db::PreparedStmt(sql, id);
    if (!rows || rows->Type() != bahamut::db::ResultSetType::Select)
    {
        throw std::runtime_error("Armoire observation query failed: " + sql);
    }
    std::vector<std::vector<std::string>> image;
    while (rows->Next())
    {
        auto& row = image.emplace_back();
        for (std::uint32_t column = 0; column < rows->ColumnCount(); ++column)
        {
            row.push_back(rows->IsNull(rows->ColumnName(column)) ? "NULL" : rows->Get<std::string>(column));
        }
    }
    return image;
}

static auto ReadArmoireSettlementSnapshot(std::uint32_t characterId, std::uint64_t reservedId)
{
    using namespace bahamut::map;
    return std::array{
        ReadArmoireTestRows("SELECT inventory.item_package,inventory.slot," + std::string(kRawItemProjection) +
                                " FROM chara_inventory AS inventory JOIN item_instances AS item ON item.id=inventory.item_instance_id" +
                                std::string(kRawItemJoins) + "WHERE inventory.character_id=? ORDER BY inventory.item_package,inventory.slot",
                            characterId),
        ReadArmoireTestRows("SELECT item_id FROM chara_armoire WHERE character_id=? ORDER BY item_id", characterId),
        ReadArmoireTestRows("SELECT class_id,equip_slot,item_instance_id FROM chara_inventory_equipment WHERE character_id=? ORDER BY class_id,equip_slot", characterId),
        ReadArmoireTestRows(kArmoireTestRawSql, reservedId)
    };
}

TEST_CASE("Armoire settlement round trips atomically with and without a modifier row", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (bool modifierRow : { false, true })
    {
        INFO("atomic round trip, raw modifier row present: " << modifierRow);
        auto seed = MakeArmoireSettlementCharacter();
        if (!modifierRow)
        {
            seed.itemPackages[0].items[0].modifiers.reset();
        }
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(seed);
        auto                                                      live            = dbInterface.db.character();
        const auto                                                consumedId      = live.itemPackages[0].items[0].serverItemId;
        const auto                                                originalRawRows = ReadArmoireTestRows(kArmoireTestRawSql, consumedId);
        // Character loading supplies full condition without creating a modifier row.
        if (!modifierRow)
        {
            live.itemPackages[0].items[0].modifiers = CharacterItemModifiers{ 13900 };
        }
        auto inactive = bahamut::db::PreparedStmt(
            "INSERT INTO chara_inventory_equipment (character_id,class_id,equip_slot,item_instance_id) VALUES (?,3,2,?)",
            live.id,
            consumedId);
        REQUIRE(inactive != nullptr);
        const auto store = PlanArmoireStore(live, {}, 8013501, kSettlementCatalog);
        const auto saved = SaveArmoireOperation(live, {}, 8013501, kSettlementCatalog, store);
        REQUIRE(saved.resultCode == InventorySaveResult::Saved);
        const auto stored = ReadArmoireSettlementSnapshot(live.id, consumedId);
        REQUIRE(stored[0].size() == 1);
        REQUIRE(std::count_if(stored[0].begin(), stored[0].end(), [](const auto& row)
                              {
                                  return row[3] == "8013501";
                              }) == 0);
        REQUIRE(stored[0][0][1] == "0");
        REQUIRE(stored[1] == std::vector<std::vector<std::string>>{ { "8013501" } });
        REQUIRE(stored[2].empty());
        REQUIRE(stored[3] == originalRawRows);
        const auto retrieve = PlanArmoireRetrieve(store.after, store.storedAfter, 8013501, kSettlementCatalog);
        dbInterface.db.TrackServerItemIdForCleanup(live.id, retrieve.generatedServerItemId);
        const auto reclaimed = SaveArmoireOperation(store.after, store.storedAfter, 8013501, kSettlementCatalog, retrieve);
        REQUIRE(reclaimed.resultCode == InventorySaveResult::Saved);
        const auto retrieved = ReadArmoireSettlementSnapshot(live.id, retrieve.generatedServerItemId);
        REQUIRE(retrieved[0].size() == 2);
        REQUIRE(std::count_if(retrieved[0].begin(), retrieved[0].end(), [](const auto& row)
                              {
                                  return row[3] == "8013501";
                              }) == 1);
        REQUIRE(retrieved[1].empty());
        REQUIRE(retrieved[0][1][2] != std::to_string(consumedId));
        REQUIRE(retrieved[3].size() == 1);
        REQUIRE(retrieved[3][0][3] == "1");
        REQUIRE(retrieved[3][0][5] == "13900");
        REQUIRE(retrieved[3][0][13] == "0");
    }
}

TEST_CASE("Armoire settlement rolls back after an inventory or membership fault", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (bool retrieve : { false, true })
    {
        for (int failureStage : { 0, 1 })
        {
            INFO("retrieve: " << retrieve << ", fault (0 inventory, 1 membership): " << failureStage);
            auto seed = MakeArmoireSettlementCharacter();
            if (retrieve)
            {
                seed.itemPackages[0].items.erase(seed.itemPackages[0].items.begin());
            }
            bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(seed);
            const auto                                                live = dbInterface.db.character();
            ArmoireState                                              stored;
            if (retrieve)
            {
                stored.storedIds.insert(8013501);
                REQUIRE(bahamut::db::PreparedStmt(std::string(kInsertArmoireItemSql), live.id, 8013501) != nullptr);
            }
            const auto plan = retrieve ? PlanArmoireRetrieve(live, stored, 8013501, kSettlementCatalog)
                                       : PlanArmoireStore(live, stored, 8013501, kSettlementCatalog);
            dbInterface.db.TrackServerItemIdForCleanup(live.id, plan.generatedServerItemId);
            const auto        beforeSnapshot = ReadArmoireSettlementSnapshot(live.id, plan.generatedServerItemId);
            const std::string membershipSql(retrieve ? kDeleteArmoireItemSql : kInsertArmoireItemSql);
            const std::string inventorySql(retrieve ? kInsertServerItemSql : kDeleteGuardedCharacterInventoryItemSql);
            if (failureStage == 1)
            {
                dbInterface.db.onNextRealQuery(inventorySql, [&]()
                                               {
                                                   dbInterface.db.onFailureOnce(membershipSql, 1);
                                               });
            }
            else
            {
                dbInterface.db.onFailureOnce(inventorySql, 1);
            }
            const auto membershipWrites = dbInterface.db.callsMatching(membershipSql).size();
            const auto result           = SaveArmoireOperation(live, stored, 8013501, kSettlementCatalog, plan);
            REQUIRE(result.resultCode == InventorySaveResult::NotSaved);
            REQUIRE(result.reason == ArmoireReason::RepositoryFailed);
            REQUIRE(dbInterface.db.callsMatching(membershipSql).size() == membershipWrites + (failureStage == 0 ? 0 : 1));
            REQUIRE(ReadArmoireSettlementSnapshot(live.id, plan.generatedServerItemId) == beforeSnapshot);
        }
    }
}

TEST_CASE("Armoire settlement fences changes made between plan and save", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (int classId : { -1, 0, static_cast<int>(bahamut::ClassId::Thm) })
    {
        INFO("change between plan and SQL, equipment class (-1 changes quality): " << classId);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeArmoireSettlementCharacter());
        const auto                                                live       = dbInterface.db.character();
        const auto                                                plan       = PlanArmoireStore(live, {}, 8013501, kSettlementCatalog);
        const auto                                                consumedId = live.itemPackages[0].items[0].serverItemId;
        auto                                                      changed    = classId < 0
                                                                                   ? bahamut::db::PreparedStmt("UPDATE item_instances SET quality=2 WHERE id=?", consumedId)
                                                                                   : bahamut::db::PreparedStmt(
                                                                                         "INSERT INTO chara_inventory_equipment (character_id,class_id,equip_slot,item_instance_id) VALUES (?,?,2,?)",
                                                                                         live.id,
                                                                                         classId,
                                                                                         consumedId);
        REQUIRE(changed != nullptr);
        const auto beforeSnapshot = ReadArmoireSettlementSnapshot(live.id, consumedId);
        const auto result         = SaveArmoireOperation(live, {}, 8013501, kSettlementCatalog, plan);
        REQUIRE(result.reason == (classId < 0 ? ArmoireReason::StaleState : ArmoireReason::Equipped));
        REQUIRE(result.resultCode == InventorySaveResult::NotSaved);
        REQUIRE(ReadArmoireSettlementSnapshot(live.id, consumedId) == beforeSnapshot);
    }
    for (int race : { 0, 1, 2, 3 })
    {
        INFO("race: 0 duplicate store, 1 deleted entitlement, 2 reserved ID, 3 replacement: " << race);
        auto       seed     = MakeArmoireSettlementCharacter();
        const bool retrieve = race == 1 || race == 2;
        if (retrieve)
        {
            seed.itemPackages[0].items.erase(seed.itemPackages[0].items.begin());
        }
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(seed);
        const auto                                                live = dbInterface.db.character();
        ArmoireState                                              stored;
        if (retrieve)
        {
            stored.storedIds.insert(8013501);
            REQUIRE(bahamut::db::PreparedStmt(std::string(kInsertArmoireItemSql), live.id, 8013501) != nullptr);
        }
        const auto plan = retrieve ? PlanArmoireRetrieve(live, stored, 8013501, kSettlementCatalog)
                                   : PlanArmoireStore(live, stored, 8013501, kSettlementCatalog);
        REQUIRE(plan.planned);
        dbInterface.db.TrackServerItemIdForCleanup(live.id, plan.generatedServerItemId);
        const auto consumedId    = live.itemPackages[0].items[0].serverItemId;
        const auto replacementId = consumedId + 100;
        if (race == 0)
        {
            REQUIRE(bahamut::db::PreparedStmt(std::string(kInsertArmoireItemSql), live.id, 8013501) != nullptr);
        }
        else if (race == 1)
        {
            REQUIRE(bahamut::db::PreparedStmt(std::string(kDeleteArmoireItemSql), live.id, 8013501) != nullptr);
        }
        else if (race == 2)
        {
            REQUIRE(bahamut::db::PreparedStmt("INSERT INTO item_instances (id,item_id,quantity,quality) VALUES (?,8013501,1,1)",
                                              plan.generatedServerItemId) != nullptr);
        }
        else
        {
            dbInterface.db.TrackServerItemIdForCleanup(live.id, replacementId);
            REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instances SET id=? WHERE id=?", replacementId, consumedId) != nullptr);
            REQUIRE(bahamut::db::PreparedStmt("UPDATE item_instance_modifiers SET item_instance_id=? WHERE item_instance_id=?",
                                              replacementId,
                                              consumedId) != nullptr);
            REQUIRE(bahamut::db::PreparedStmt("UPDATE chara_inventory SET item_instance_id=? WHERE character_id=? AND item_instance_id=?",
                                              replacementId,
                                              live.id,
                                              consumedId) != nullptr);
        }
        const auto reservedId        = retrieve ? plan.generatedServerItemId : consumedId;
        const auto beforeSnapshot    = ReadArmoireSettlementSnapshot(live.id, reservedId);
        const auto replacementBefore = ReadArmoireTestRows(kArmoireTestRawSql, replacementId);
        const auto result            = SaveArmoireOperation(live, stored, 8013501, kSettlementCatalog, plan);
        const auto expectedReason    = race == 0   ? ArmoireReason::AlreadyStored
                                       : race == 1 ? ArmoireReason::NotStored
                                                   : ArmoireReason::StaleState;
        REQUIRE(result.reason == expectedReason);
        REQUIRE(result.resultCode == InventorySaveResult::NotSaved);
        REQUIRE(ReadArmoireSettlementSnapshot(live.id, reservedId) == beforeSnapshot);
        REQUIRE(ReadArmoireTestRows(kArmoireTestRawSql, replacementId) == replacementBefore);
    }
}

TEST_CASE("ArmoireSaveOperation lost save reply leaves the rows to decide", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (bool retrieve : { false, true })
    {
        for (bool applied : { false, true })
        {
            INFO("retrieve: " << retrieve << ", saved behind the lost reply: " << applied);
            auto seed = MakeArmoireSettlementCharacter();
            if (retrieve)
            {
                seed.itemPackages[0].items.erase(seed.itemPackages[0].items.begin());
            }
            bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(seed);
            const auto                                                live = dbInterface.db.character();
            ArmoireState                                              stored;
            if (retrieve)
            {
                stored.storedIds.insert(8013501);
                REQUIRE(bahamut::db::PreparedStmt(std::string(kInsertArmoireItemSql), live.id, 8013501) != nullptr);
            }
            else
            {
                REQUIRE(bahamut::db::PreparedStmt(
                            "INSERT INTO chara_inventory_equipment (character_id,class_id,equip_slot,item_instance_id) VALUES (?,3,2,?)",
                            live.id,
                            live.itemPackages[0].items[0].serverItemId) != nullptr);
            }
            const auto plan = retrieve ? PlanArmoireRetrieve(live, stored, 8013501, kSettlementCatalog)
                                       : PlanArmoireStore(live, stored, 8013501, kSettlementCatalog);
            REQUIRE(plan.planned);
            dbInterface.db.TrackServerItemIdForCleanup(live.id, plan.generatedServerItemId);
            const auto affectedId     = retrieve ? plan.generatedServerItemId : live.itemPackages[0].items[0].serverItemId;
            const auto beforeSnapshot = ReadArmoireSettlementSnapshot(live.id, affectedId);
            if (applied)
            {
                dbInterface.db.onNextCommit([]()
                                            {
                                            },
                                            true);
            }
            else
            {
                // COMMIT never reaches the connector, so the acknowledged rollback keeps the old rows.
                dbInterface.db.onFailureOnce("COMMIT", 2013);
            }
            const auto result = SaveArmoireOperation(live, stored, 8013501, kSettlementCatalog, plan);
            REQUIRE(result.resultCode == InventorySaveResult::Unknown);
            REQUIRE(result.reason == ArmoireReason::RepositoryUncertain);
            const auto afterSnapshot = ReadArmoireSettlementSnapshot(live.id, affectedId);
            if (!applied)
            {
                REQUIRE(afterSnapshot == beforeSnapshot);
                continue;
            }
            const std::vector<std::vector<std::string>> expectedSet = retrieve ? std::vector<std::vector<std::string>>{}
                                                                               : std::vector<std::vector<std::string>>{ { "8013501" } };
            REQUIRE(afterSnapshot[1] == expectedSet);
            REQUIRE(afterSnapshot[0].size() == (retrieve ? 2 : 1));
            REQUIRE(afterSnapshot[3].size() == 1);
            if (!retrieve)
            {
                REQUIRE(afterSnapshot[3] == beforeSnapshot[3]);
                REQUIRE(afterSnapshot[2].empty());
            }
        }
    }
}

TEST_CASE("ArmoireSettle lost save reply resyncs from the rows", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;
    using bahamut::protocol::MapServerOpcode;
    const bool applied = GENERATE(true, false);
    INFO("saved behind the lost reply: " << applied);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeArmoireSettlementCharacter());
    auto                                                      zones = MakeZoneRegistry();
    SeededMapRuntime                                          runtime(zones);
    PrimeLoggedInRuntime(runtime);
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    std::vector<bahamut::protocol::SubPacket> sends;
    REQUIRE(runtime.Inventory().OpenArmoire(0x100, sends).success);
    sends.clear();
    const auto before     = *session->character;
    const auto writeCount = [&]()
    {
        return std::count_if(dbInterface.db.calls().begin(), dbInterface.db.calls().end(), [](const auto& call)
                             {
                                 // Every character load prunes expired vars.
                                 return (call.query.starts_with("INSERT") || call.query.starts_with("DELETE") || call.query.starts_with("UPDATE")) &&
                                        call.query.find("chara_vars") == std::string::npos;
                             });
    };
    if (applied)
    {
        dbInterface.db.onNextCommit([]()
                                    {
                                    },
                                    true);
    }
    else
    {
        dbInterface.db.onFailureOnce("COMMIT", 2013U);
    }
    const auto result = runtime.Inventory().SettleArmoireOperation(0x100, false, 8013501, kSettlementCatalog, sends);
    REQUIRE(!result.success);
    REQUIRE(result.reason == ArmoireReason::RepositoryUncertain);
    REQUIRE(sends.empty());
    REQUIRE(runtime.DrainPendingSessionSends(0x100).empty());
    REQUIRE(!session->armoireHold);
    REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    REQUIRE(!session->savedArmoire.has_value());
    REQUIRE(session->character->itemPackages[0].items.size() == before.itemPackages[0].items.size());
    for (std::size_t slot = 0; slot < before.itemPackages[0].items.size(); ++slot)
    {
        REQUIRE(session->character->itemPackages[0].items[slot].serverItemId == before.itemPackages[0].items[slot].serverItemId);
    }

    const auto writesAfterSave = writeCount();
    REQUIRE(!runtime.Inventory().SettleArmoireOperation(0x100, false, 8032401, { 1, 0, true, true }, sends).success);
    REQUIRE(!runtime.Inventory().OpenArmoire(0x100, sends).success);
    REQUIRE(sends.empty());
    REQUIRE(writeCount() == writesAfterSave);

    runtime.TickInventoryReload();
    REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    const auto saved = LoadCharacterCore(0x100);
    REQUIRE(saved.Succeeded());
    REQUIRE(saved.character.has_value());
    const auto* rows = FindCharacterPackage(*saved.character, kCharacterItemPackageNormal);
    const auto* live = FindCharacterPackage(*session->character, kCharacterItemPackageNormal);
    REQUIRE(rows != nullptr);
    REQUIRE(live != nullptr);
    REQUIRE(rows->items.size() == (applied ? 1U : 2U));
    REQUIRE(live->items.size() == rows->items.size());
    for (std::size_t slot = 0; slot < rows->items.size(); ++slot)
    {
        REQUIRE(live->items[slot].serverItemId == rows->items[slot].serverItemId);
        REQUIRE(live->items[slot].quantity == rows->items[slot].quantity);
    }

    REQUIRE(runtime.Inventory().OpenArmoire(0x100, sends).success);
    REQUIRE(sends.size() == 1);
    REQUIRE(HasOpcode(sends.front(), MapServerOpcode::SetPlayerItemStorage));
    std::vector<std::uint8_t> expectedBits(0x30, 0);
    expectedBits[0] = applied ? 1 : 0;
    REQUIRE(sends.front().payload == expectedBits);
    REQUIRE(session->savedArmoire.has_value());
    REQUIRE(session->savedArmoire->storedIds.empty() == !applied);
    REQUIRE(writeCount() == writesAfterSave);
}

TEST_CASE("ArmoireSettle lost save reply fences normal inventory changes", "[map][armoire][map-runtime-inventory]")
{
    using namespace bahamut::map;
    INFO("the in-flight hold and the unknown hold both refuse a stack update until reload");
    auto character = MakeArmoireSettlementCharacter();
    // The fenced inventory before state requires a catalog row for every stack.
    character.itemPackages[0].items.push_back({ 7002, 10006001, 9, 1 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    lua.itemDataEntries = { MapLuaItemEntry{ .itemId = 10006001, .maxStack = 99 } };
    SeededMapRuntime runtime(zones, lua);
    PrimeLoggedInRuntime(runtime);
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    auto* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    const auto                                storedItemId = session->character->itemPackages[0].items[0].serverItemId;
    std::vector<bahamut::protocol::SubPacket> sends;
    REQUIRE(runtime.Inventory().OpenArmoire(0x100, sends).success);
    sends.clear();
    const auto refusedAdd = [&]()
    {
        const auto beforeAttemptedAdd = ReadArmoireSettlementSnapshot(0x100, storedItemId);
        const auto callsBeforeAdd     = dbInterface.db.calls().size();
        const auto addResult          = runtime.Inventory().ItemPackageAddItem(0x100, 0x100, kCharacterItemPackageNormal, 10006001, 3, 1);
        REQUIRE(dbInterface.db.calls().size() == callsBeforeAdd);
        REQUIRE(ReadArmoireSettlementSnapshot(0x100, storedItemId) == beforeAttemptedAdd);
        REQUIRE(addResult.Succeeded() == false);
        REQUIRE(addResult.clientSends.empty());
    };
    bool savingObserved = false;
    dbInterface.db.onNextCommit([&]
                                {
                                    INFO("real COMMIT completed while the native save still owns its hold");
                                    savingObserved = true;
                                    REQUIRE(session->armoireHold);
                                    refusedAdd();
                                },
                                true);
    const auto settled = runtime.Inventory().SettleArmoireOperation(0x100, false, 8013501, kSettlementCatalog, sends);
    REQUIRE(settled.reason == ArmoireReason::RepositoryUncertain);
    REQUIRE(savingObserved);
    REQUIRE(sends.empty());
    REQUIRE(!session->armoireHold);
    refusedAdd();

    runtime.TickInventoryReload();
    REQUIRE(session->airshipInventoryStatus == AirshipInventoryStatus::Current);
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    const auto addResult = runtime.Inventory().ItemPackageAddItem(0x100, 0x100, kCharacterItemPackageNormal, 10006001, 3, 1);
    REQUIRE(addResult.Succeeded());
    const auto saved = LoadCharacterCore(0x100);
    REQUIRE(saved.Succeeded());
    REQUIRE(saved.character.has_value());
    const auto* normal = FindCharacterPackage(*saved.character, kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    const auto stack = std::find_if(normal->items.begin(), normal->items.end(), [](const auto& item)
                                    {
                                        return item.itemId == 10006001;
                                    });
    REQUIRE(stack != normal->items.end());
    REQUIRE(stack->quantity == 12);
}

static bool HasExactOpcodes(
    const bahamut::map::MapRuntimeResult&               result,
    std::span<const bahamut::protocol::MapServerOpcode> expected)
{
    if (result.clientSends.size() != expected.size())
    {
        return false;
    }
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        if (!HasOpcode(result.clientSends[index], expected[index]))
        {
            return false;
        }
    }
    return true;
}

struct EquipmentRequestObservation
{
    bahamut::map::MapRuntimeResult             result;
    std::optional<bahamut::map::CharacterCore> character;
    // The rows as reloaded from the database before the fixture is torn down.
    std::optional<bahamut::map::CharacterCore> saved;
    std::vector<SavedItemChangeCall>           saves;
};

// An item already worn in a slot when the request starts.
struct WornEquipment
{
    std::uint16_t                 equipSlot = 0;
    bahamut::map::MapLuaItemEntry item;
};

static EquipmentRequestObservation RunEquipmentRequest(
    bahamut::map::MapLuaItemEntry                itemData,
    std::uint8_t                                 classId,
    std::uint8_t                                 jobId,
    std::uint16_t                                level,
    std::uint16_t                                equipSlot,
    std::uint64_t                                serverItemId   = 7100,
    std::uint16_t                                sourceItemSlot = 0,
    std::optional<bahamut::map::MapLuaItemEntry> mainHand       = std::nullopt,
    std::optional<bahamut::map::MapLuaItemEntry> offHand        = std::nullopt,
    std::vector<WornEquipment>                   worn           = {},
    bool                                         fullBag        = false)
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkill        = bahamut::ClassIdFromValue(classId);
    character.parameters.mainSkillLevel   = level;
    character.currentJob                  = bahamut::ClassIdFromValue(jobId);
    character.playTime                    = 1;
    // Seeded equipment rows take this class id, so a pre-equipped slot 1 is
    // the class's own row rather than a common one.
    character.activeEquipment.classId = bahamut::ClassIdFromValue(classId);
    static_cast<void>(character.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(classId), level));

    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items.push_back({ serverItemId, itemData.itemId, 1, 1 });
            if (mainHand.has_value())
            {
                package.items.push_back({ 7200, mainHand->itemId, 1, 1 });
                character.activeEquipment.entries.push_back({ 0, 7200, mainHand->itemId, package.items.size() - 1U });
            }
            if (offHand.has_value())
            {
                package.items.push_back({ 7300, offHand->itemId, 1, 1 });
                character.activeEquipment.entries.push_back({ 1, 7300, offHand->itemId, package.items.size() - 1U });
            }
            std::uint64_t wornServerItemId = 7400;
            for (const WornEquipment& piece : worn)
            {
                package.items.push_back({ wornServerItemId, piece.item.itemId, 1, 1 });
                character.activeEquipment.entries.push_back(
                    { piece.equipSlot, wornServerItemId, piece.item.itemId, package.items.size() - 1U });
                ++wornServerItemId;
            }
            // Worn items keep their bag slots, so a full bag has no room to
            // spare for anything but the pieces already in it.
            const std::optional<std::uint16_t> capacity =
                bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageNormal);
            REQUIRE(capacity.has_value());
            for (std::uint64_t fillerId = 8000; fullBag && package.items.size() < *capacity; ++fillerId)
            {
                package.items.push_back({ fillerId, 10006001, 1, 1 });
            }
            break;
        }
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(
        std::move(character));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.itemDataEntries.push_back(std::move(itemData));
    if (mainHand.has_value())
    {
        luaRuntime.itemDataEntries.push_back(*mainHand);
    }
    if (offHand.has_value())
    {
        luaRuntime.itemDataEntries.push_back(*offHand);
    }
    for (const WornEquipment& piece : worn)
    {
        luaRuntime.itemDataEntries.push_back(piece.item);
    }

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = equipSlot;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = bahamut::map::kCharacterItemPackageNormal;
    equip.sourceItemSlot      = sourceItemSlot;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    EquipmentRequestObservation    observation;
    bahamut::map::MapRuntimeResult sessionBegin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    // TestChar assigns a saved id to malformed zero-id fixture rows while
    // seeding the database. Restore the malformed identity after hydration so
    // the request reaches the same runtime boundary as a forged row.
    if (serverItemId == 0 && sessionBegin.Succeeded())
    {
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
        if (session != nullptr && session->character.has_value())
        {
            for (bahamut::map::CharacterItemPackage& package : session->character->itemPackages)
            {
                if (package.packageId == bahamut::map::kCharacterItemPackageNormal &&
                    sourceItemSlot < package.items.size())
                {
                    package.items[sourceItemSlot].serverItemId = 0;
                    break;
                }
            }
        }
    }
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    if (!sessionBegin.Succeeded() || !bytes.has_value())
    {
        observation.result = std::move(sessionBegin);
    }
    else
    {
        observation.result = RunControlThenClientStream(
            runtime,
            std::move(sessionBegin),
            *bytes);
    }

    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session != nullptr && session->character.has_value())
    {
        observation.character = *session->character;
    }
    const bahamut::map::CharacterLoadResult reloaded = bahamut::map::LoadCharacterCore(0x100);
    if (reloaded.Succeeded())
    {
        observation.saved = reloaded.character;
    }
    observation.saves = SavedItemChangeCalls(dbInterface.db);
    return observation;
}

TEST_CASE("Equipment request enforces hard item levels", "[map][map-runtime-inventory]")
{
    bahamut::map::MapLuaItemEntry hammer;
    hammer.itemId         = 6020004;
    hammer.category       = "Normal/ToolItem";
    hammer.mainSkill      = static_cast<std::uint8_t>(bahamut::ClassId::Bsm);
    hammer.equipPoint     = 39;
    hammer.equipmentLevel = 8;
    hammer.levelType      = 1;
    hammer.isEquipment    = true;
    hammer.compatibility  = 2138;
    hammer.equipTribe     = 29;

    const EquipmentRequestObservation under = RunEquipmentRequest(
        hammer,
        static_cast<std::uint8_t>(bahamut::ClassId::Bsm),
        0,
        7,
        0);
    REQUIRE_FALSE(under.result.Succeeded());
    REQUIRE(under.saves.empty());
    REQUIRE(under.character.has_value());
    CHECK(under.character->itemPackages[0].items.size() == 1);
    CHECK(under.character->itemPackages[0].items[0].itemId == 6020004);

    const EquipmentRequestObservation atLevel = RunEquipmentRequest(
        hammer,
        static_cast<std::uint8_t>(bahamut::ClassId::Bsm),
        0,
        8,
        0);
    REQUIRE(atLevel.result.Succeeded());
    REQUIRE(atLevel.character.has_value());
    CHECK(atLevel.character->activeEquipment.entries.size() == 1);
    CHECK(atLevel.character->activeEquipment.entries[0].serverItemId == 7100);

    hammer.levelType                       = 0;
    const EquipmentRequestObservation soft = RunEquipmentRequest(
        hammer,
        static_cast<std::uint8_t>(bahamut::ClassId::Bsm),
        0,
        1,
        0);
    REQUIRE(soft.result.Succeeded());
    REQUIRE(soft.character.has_value());
    CHECK(soft.character->activeEquipment.entries.size() == 1);
    CHECK(soft.character->activeEquipment.entries[0].serverItemId == 7100);
}

TEST_CASE("Equipment request maps catalog pack items", "[map][map-runtime-inventory]")
{
    struct CatalogEquipment
    {
        std::uint32_t itemId;
        const char*   name;
        std::uint32_t maxStack;
        std::int32_t  mainSkill;
        std::int32_t  equipPoint;
        std::int32_t  equipmentLevel;
        std::int32_t  compatibility;
        std::uint8_t  classId;
    };

    // These rows mirror the catalog projections in sql/item.sql and
    // sql/equipment.sql; QueryItems remains the production projection owner.
    constexpr std::array catalogItems = {
        CatalogEquipment{ 3920001, "Dated Bronze Arrow", 999, 7, 6, 3, 2133, static_cast<std::uint8_t>(bahamut::ClassId::Arc) },
        CatalogEquipment{ 3940001, "Bloodworm", 99, 41, 6, 2, 2147, static_cast<std::uint8_t>(bahamut::ClassId::Fsh) },
    };

    const auto makeCatalogItem = [](const CatalogEquipment& row)
    {
        bahamut::map::MapLuaItemEntry item;
        item.itemId         = row.itemId;
        item.name           = row.name;
        item.category       = "Normal/StandardItem";
        item.maxStack       = row.maxStack;
        item.mainSkill      = row.mainSkill;
        item.equipPoint     = row.equipPoint;
        item.equipmentLevel = row.equipmentLevel;
        item.levelType      = 0;
        item.compatibility  = row.compatibility;
        item.equipTribe     = 29;
        item.isEquipment    = true;
        return item;
    };

    std::uint64_t serverItemId = 7200;
    for (const CatalogEquipment& row : catalogItems)
    {
        const bahamut::map::MapLuaItemEntry item     = makeCatalogItem(row);
        const EquipmentRequestObservation   accepted = RunEquipmentRequest(
            item,
            row.classId,
            0,
            static_cast<std::uint16_t>(row.equipmentLevel),
            5,
            serverItemId);
        REQUIRE(accepted.result.Succeeded());
        REQUIRE(accepted.character.has_value());

        const bahamut::map::CharacterItemPackage* normal = FindCharacterPackage(
            *accepted.character,
            bahamut::map::kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        REQUIRE(normal->items.size() == 1);
        CHECK(normal->items[0].serverItemId == serverItemId);
        CHECK(normal->items[0].itemId == row.itemId);
        CHECK(normal->items[0].quantity == 1);

        REQUIRE(accepted.character->activeEquipment.entries.size() == 1);
        const bahamut::map::CharacterEquipmentEntry& equipment =
            accepted.character->activeEquipment.entries[0];
        CHECK(equipment.equipSlot == 5);
        CHECK(equipment.serverItemId == serverItemId);
        CHECK(equipment.itemId == row.itemId);
        REQUIRE(equipment.normalItemIndex.has_value());
        CHECK(*equipment.normalItemIndex == 0);

        REQUIRE(accepted.saves.size() == 1);
        CHECK(accepted.saves[0].kind ==
              bahamut::map::ItemChangeKind::EquipItem);
        // EquipItem records the equipment class bucket in packageId.
        CHECK(accepted.saves[0].packageId == row.classId);
        CHECK(accepted.saves[0].slot == 5);
        CHECK(accepted.saves[0].item.serverItemId == serverItemId);

        const EquipmentRequestObservation pouch = RunEquipmentRequest(
            item,
            row.classId,
            0,
            static_cast<std::uint16_t>(row.equipmentLevel),
            6,
            serverItemId + 100);
        CHECK_FALSE(pouch.result.Succeeded());
        CHECK(pouch.saves.empty());
        REQUIRE(pouch.character.has_value());
        const bahamut::map::CharacterItemPackage* pouchNormal =
            FindCharacterPackage(
                *pouch.character,
                bahamut::map::kCharacterItemPackageNormal);
        REQUIRE(pouchNormal != nullptr);
        REQUIRE(pouchNormal->items.size() == 1);
        CHECK(pouchNormal->items[0].serverItemId == serverItemId + 100);
        CHECK(pouchNormal->items[0].itemId == row.itemId);
        CHECK(pouch.character->activeEquipment.entries.empty());

        ++serverItemId;
    }

    bahamut::map::MapLuaItemEntry throwingWeapon;
    throwingWeapon.itemId         = 3910306;
    throwingWeapon.name           = "Iron Azagai";
    throwingWeapon.category       = "Normal/StandardItem";
    throwingWeapon.maxStack       = 99;
    throwingWeapon.mainSkill      = static_cast<std::uint8_t>(bahamut::ClassId::Lnc);
    throwingWeapon.equipPoint     = 5;
    throwingWeapon.equipmentLevel = 47;
    throwingWeapon.levelType      = 0;
    throwingWeapon.compatibility  = 2134;
    throwingWeapon.equipTribe     = 29;
    throwingWeapon.isEquipment    = true;

    const EquipmentRequestObservation throwingAccepted = RunEquipmentRequest(
        throwingWeapon,
        static_cast<std::uint8_t>(bahamut::ClassId::Lnc),
        0,
        47,
        4,
        7300);
    REQUIRE(throwingAccepted.result.Succeeded());
    REQUIRE(throwingAccepted.character.has_value());
    REQUIRE(throwingAccepted.character->activeEquipment.entries.size() == 1);
    CHECK(throwingAccepted.character->activeEquipment.entries[0].equipSlot == 4);
    CHECK(throwingAccepted.character->activeEquipment.entries[0].serverItemId == 7300);
    CHECK(throwingAccepted.character->activeEquipment.entries[0].itemId == 3910306);
}

TEST_CASE("Equipment request uses retail compatibility matrix", "[map][map-runtime-inventory]")
{
    struct JobEquipment
    {
        std::uint8_t  classId;
        std::uint8_t  jobId;
        std::uint32_t compatibility;
        std::uint32_t unfinishedWeaponId;
        std::int32_t  weaponMainSkill;
        std::int32_t  weaponEquipPoint;
        std::uint32_t afBodyId;
    };

    constexpr std::array jobEquipment = {
        JobEquipment{ static_cast<std::uint8_t>(bahamut::ClassId::Pug), static_cast<std::uint8_t>(bahamut::ClassId::Mnk), 2119, 4020401, 2, 37, 8032702 },
        JobEquipment{ static_cast<std::uint8_t>(bahamut::ClassId::Gla), static_cast<std::uint8_t>(bahamut::ClassId::Pld), 2120, 4030601, 3, 36, 8032701 },
        JobEquipment{ static_cast<std::uint8_t>(bahamut::ClassId::Mrd), static_cast<std::uint8_t>(bahamut::ClassId::War), 2121, 4040501, 4, 37, 8032703 },
        JobEquipment{ static_cast<std::uint8_t>(bahamut::ClassId::Arc), static_cast<std::uint8_t>(bahamut::ClassId::Brd), 2122, 4070401, 7, 38, 8032705 },
        JobEquipment{ static_cast<std::uint8_t>(bahamut::ClassId::Lnc), static_cast<std::uint8_t>(bahamut::ClassId::Drg), 2123, 4080501, 8, 37, 8032704 },
        JobEquipment{ static_cast<std::uint8_t>(bahamut::ClassId::Thm), static_cast<std::uint8_t>(bahamut::ClassId::Blm), 2124, 5020401, 22, 37, 8032707 },
        JobEquipment{ static_cast<std::uint8_t>(bahamut::ClassId::Cnj), static_cast<std::uint8_t>(bahamut::ClassId::Whm), 2125, 5030401, 23, 37, 8032706 },
    };

    for (std::size_t index = 0; index < jobEquipment.size(); ++index)
    {
        const JobEquipment& job = jobEquipment[index];
        const std::uint8_t  otherClass =
            jobEquipment[(index + 1) % jobEquipment.size()].classId;
        const std::uint8_t otherJobId =
            jobEquipment[(index + 1) % jobEquipment.size()].jobId;

        const auto checkEquipment = [&](std::uint32_t itemId,
                                        std::int32_t  mainSkill,
                                        std::int32_t  equipPoint,
                                        std::uint16_t equipSlot)
        {
            INFO(itemId);
            bahamut::map::MapLuaItemEntry item;
            item.itemId         = itemId;
            item.category       = "Normal/StandardItem";
            item.mainSkill      = mainSkill;
            item.equipPoint     = equipPoint;
            item.equipmentLevel = 50;
            item.levelType      = 1;
            item.isEquipment    = true;
            item.compatibility  = job.compatibility;
            item.equipTribe     = 29;

            const EquipmentRequestObservation accepted = RunEquipmentRequest(
                item,
                job.classId,
                job.jobId,
                50,
                equipSlot);
            REQUIRE(accepted.result.Succeeded());
            REQUIRE(accepted.character.has_value());
            REQUIRE(accepted.character->activeEquipment.entries.size() == 1);
            CHECK(accepted.character->activeEquipment.entries[0].equipSlot == equipSlot);
            CHECK(accepted.character->activeEquipment.entries[0].serverItemId == 7100);

            const EquipmentRequestObservation classOnly = RunEquipmentRequest(
                item,
                job.classId,
                0,
                50,
                equipSlot);
            CHECK_FALSE(classOnly.result.Succeeded());
            CHECK(classOnly.saves.empty());

            const EquipmentRequestObservation wrongBaseClass = RunEquipmentRequest(
                item,
                otherClass,
                job.jobId,
                50,
                equipSlot);
            CHECK_FALSE(wrongBaseClass.result.Succeeded());
            CHECK(wrongBaseClass.saves.empty());

            const EquipmentRequestObservation otherJobResult = RunEquipmentRequest(
                item,
                job.classId,
                otherJobId,
                50,
                equipSlot);
            CHECK_FALSE(otherJobResult.result.Succeeded());
            CHECK(otherJobResult.saves.empty());
        };

        checkEquipment(job.unfinishedWeaponId, job.weaponMainSkill, job.weaponEquipPoint, 0);
        checkEquipment(job.afBodyId, 0, 11, 10);
    }

    bahamut::map::MapLuaItemEntry shield;
    shield.itemId                                   = 4100810;
    shield.category                                 = "Normal/ShieldItem";
    shield.mainSkill                                = 10;
    shield.equipPoint                               = 2;
    shield.equipmentLevel                           = 50;
    shield.levelType                                = 1;
    shield.isEquipment                              = true;
    shield.compatibility                            = 2120;
    shield.equipTribe                               = 29;
    const EquipmentRequestObservation paladinShield = RunEquipmentRequest(
        shield,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        static_cast<std::uint8_t>(bahamut::ClassId::Pld),
        50,
        1);
    CHECK(paladinShield.result.Succeeded());

    // Retail compatibility key 2117 admits Gladiator, Paladin, Conjurer and
    // White Mage; key 2107 admits Thaumaturgy and Black Mage only.
    bahamut::map::MapLuaItemEntry roundShield = shield;
    roundShield.itemId                        = 4100106;
    roundShield.compatibility                 = 2117;
    CHECK(RunEquipmentRequest(roundShield, static_cast<std::uint8_t>(bahamut::ClassId::Cnj), 0, 50, 1).result.Succeeded());
    CHECK_FALSE(RunEquipmentRequest(roundShield, static_cast<std::uint8_t>(bahamut::ClassId::Thm), 0, 50, 1).result.Succeeded());

    bahamut::map::MapLuaItemEntry warlockBuckler = shield;
    warlockBuckler.itemId                        = 4100508;
    warlockBuckler.compatibility                 = 2107;
    CHECK(RunEquipmentRequest(warlockBuckler, static_cast<std::uint8_t>(bahamut::ClassId::Thm), 0, 50, 1).result.Succeeded());
    CHECK_FALSE(RunEquipmentRequest(warlockBuckler, static_cast<std::uint8_t>(bahamut::ClassId::Cnj), 0, 50, 1).result.Succeeded());

    // A one-handed scepter (equip point 36) leaves the shield hand free; a
    // two-handed staff (37) does not.
    bahamut::map::MapLuaItemEntry scepter;
    scepter.itemId         = 5020001;
    scepter.category       = "Normal/WeaponItem";
    scepter.mainSkill      = static_cast<std::uint8_t>(bahamut::ClassId::Thm);
    scepter.equipPoint     = 36;
    scepter.equipmentLevel = 1;
    scepter.isEquipment    = true;
    scepter.compatibility  = warlockBuckler.compatibility;
    scepter.equipTribe     = 29;
    CHECK(RunEquipmentRequest(warlockBuckler, static_cast<std::uint8_t>(bahamut::ClassId::Thm), 0, 50, 1, 7100, 0, scepter).result.Succeeded());
    bahamut::map::MapLuaItemEntry staff = scepter;
    staff.itemId                        = 5020101;
    staff.equipPoint                    = 37;
    CHECK_FALSE(RunEquipmentRequest(warlockBuckler, static_cast<std::uint8_t>(bahamut::ClassId::Thm), 0, 50, 1, 7100, 0, staff).result.Succeeded());

    bahamut::map::MapLuaItemEntry unknown;
    unknown.itemId                                  = 9999001;
    unknown.category                                = "Normal/StandardItem";
    unknown.equipPoint                              = 11;
    unknown.equipmentLevel                          = 1;
    unknown.levelType                               = 1;
    unknown.isEquipment                             = true;
    unknown.compatibility                           = 999999;
    unknown.equipTribe                              = 29;
    const EquipmentRequestObservation unknownResult = RunEquipmentRequest(
        unknown,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        0,
        50,
        10);
    CHECK_FALSE(unknownResult.result.Succeeded());
    CHECK(unknownResult.saves.empty());
}

// Catalog equip point 37 is a two-handed main hand; retail compatibility key
// 1004 admits Thaumaturgy for the class-change fixtures below.
static bahamut::map::MapLuaItemEntry MakeTwoHandedStaff(std::uint32_t itemId)
{
    bahamut::map::MapLuaItemEntry staff;
    staff.itemId             = itemId;
    staff.name               = "Test Staff";
    staff.category           = "Staff";
    staff.maxStack           = 1;
    staff.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Thm);
    staff.weaponDamagePower  = 10;
    staff.damageIntervalMs   = 2500;
    staff.isEquipment        = true;
    staff.equipmentLevel     = 1;
    staff.levelType          = 1;
    staff.compatibility      = 1004;
    staff.equipTribe         = 29;
    staff.graphicWeaponId    = 76;
    staff.graphicEquipmentId = 1;
    staff.graphicVariantId   = 10;
    staff.equipPoint         = 37;
    return staff;
}

// Retail key 2107 admits Thaumaturgy and Black Mage (item 4100508).
static bahamut::map::MapLuaItemEntry MakeWarlockBuckler(std::uint32_t itemId)
{
    bahamut::map::MapLuaItemEntry buckler;
    buckler.itemId             = itemId;
    buckler.name               = "Test Buckler";
    buckler.category           = "Normal/ShieldItem";
    buckler.maxStack           = 1;
    buckler.mainSkill          = 10;
    buckler.equipPoint         = 2;
    buckler.isEquipment        = true;
    buckler.equipmentLevel     = 1;
    buckler.levelType          = 1;
    buckler.compatibility      = 2107;
    buckler.equipTribe         = 29;
    buckler.graphicWeaponId    = 5;
    buckler.graphicEquipmentId = 1;
    return buckler;
}

TEST_CASE("Two-handed main hand equip removes the worn shield", "[map][inventory][map-runtime-inventory]")
{
    using bahamut::map::CharacterAppearanceSlot;

    const bahamut::map::MapLuaItemEntry staff   = MakeTwoHandedStaff(5020101);
    const bahamut::map::MapLuaItemEntry buckler = MakeWarlockBuckler(4100508);
    const EquipmentRequestObservation   swapped = RunEquipmentRequest(
        staff,
        static_cast<std::uint8_t>(bahamut::ClassId::Thm),
        0,
        50,
        0,
        7100,
        0,
        std::nullopt,
        buckler);

    REQUIRE(swapped.result.Succeeded());
    REQUIRE(swapped.character.has_value());
    REQUIRE(swapped.saved.has_value());
    for (const bahamut::map::CharacterCore* character : { &*swapped.character, &*swapped.saved })
    {
        REQUIRE(character->activeEquipment.entries.size() == 1);
        CHECK(character->activeEquipment.entries[0].equipSlot == 0);
        CHECK(character->activeEquipment.entries[0].serverItemId == 7100);
        CHECK(character->appearance.GetId(CharacterAppearanceSlot::OffHand) == 0);
        // Removing the shield from the slot keeps the item itself.
        const bahamut::map::CharacterItemPackage* normal =
            FindCharacterPackage(*character, bahamut::map::kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        CHECK(std::ranges::any_of(normal->items, [](const auto& item)
                                  {
                                      return item.serverItemId == 7300;
                                  }));
    }
    // The client sees the emptied off-hand through the usual appearance send.
    CHECK(std::ranges::any_of(swapped.result.clientSends, [](const auto& packet)
                              {
                                  return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorAppearance);
                              }));

    // Naming the shield hand explicitly over a two-handed main hand stays refused.
    CHECK_FALSE(RunEquipmentRequest(buckler, static_cast<std::uint8_t>(bahamut::ClassId::Thm), 0, 50, 1, 7100, 0, staff).result.Succeeded());
}

// Retail catalog rows: 8010012 Darksteel Celata (equip point 9), 8030116
// Darksteel Cuirass (11) and 8032805 Heavy Darksteel Armor (42, which covers
// the head and body slots).
static bahamut::map::MapLuaItemEntry MakeCatalogArmorItem(
    std::uint32_t itemId,
    std::int32_t  equipPoint,
    std::int32_t  compatibility,
    std::int32_t  equipmentLevel,
    std::int32_t  levelType)
{
    bahamut::map::MapLuaItemEntry item;
    item.itemId             = itemId;
    item.name               = "Test Armor";
    item.category           = "Normal/StandardItem";
    item.maxStack           = 1;
    item.equipPoint         = equipPoint;
    item.equipmentLevel     = equipmentLevel;
    item.levelType          = levelType;
    item.compatibility      = compatibility;
    item.equipTribe         = 29;
    item.isEquipment        = true;
    item.graphicEquipmentId = 3;
    item.graphicVariantId   = 4;
    return item;
}

static bahamut::map::MapLuaItemEntry MakeCelata()
{
    return MakeCatalogArmorItem(8010012, 9, 1102, 1, 0);
}

static bahamut::map::MapLuaItemEntry MakeCuirass()
{
    return MakeCatalogArmorItem(8030116, 11, 1102, 1, 0);
}

static bahamut::map::MapLuaItemEntry MakeHeavyDarksteelArmor()
{
    return MakeCatalogArmorItem(8032805, 42, 2155, 49, 1);
}

static std::vector<std::uint16_t> EquippedSlots(const bahamut::map::CharacterCore& character)
{
    std::vector<std::uint16_t> slots;
    for (const bahamut::map::CharacterEquipmentEntry& entry : character.activeEquipment.entries)
    {
        if (entry.itemId != 0)
        {
            slots.push_back(entry.equipSlot);
        }
    }
    std::ranges::sort(slots);
    return slots;
}

static bool BagHoldsServerItem(const bahamut::map::CharacterCore& character, std::uint64_t serverItemId)
{
    const bahamut::map::CharacterItemPackage* normal =
        FindCharacterPackage(character, bahamut::map::kCharacterItemPackageNormal);
    return normal != nullptr &&
           std::ranges::any_of(normal->items, [serverItemId](const auto& item)
                               {
                                   return item.serverItemId == serverItemId;
                               });
}

TEST_CASE("Multi-slot armor equip moves the covered helmet to the bag", "[map][inventory][map-runtime-inventory]")
{
    using bahamut::map::CharacterAppearanceSlot;

    const EquipmentRequestObservation swapped = RunEquipmentRequest(
        MakeHeavyDarksteelArmor(),
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        0,
        50,
        10,
        7100,
        0,
        std::nullopt,
        std::nullopt,
        { WornEquipment{ 8, MakeCelata() } });

    REQUIRE(swapped.result.Succeeded());
    REQUIRE(swapped.character.has_value());
    REQUIRE(swapped.saved.has_value());
    for (const bahamut::map::CharacterCore* character : { &*swapped.character, &*swapped.saved })
    {
        CHECK(EquippedSlots(*character) == std::vector<std::uint16_t>{ 10 });
        REQUIRE(character->activeEquipment.entries.size() == 1);
        CHECK(character->activeEquipment.entries[0].serverItemId == 7100);
        CHECK(character->appearance.GetId(CharacterAppearanceSlot::HeadGear) == 0);
        CHECK(character->appearance.GetId(CharacterAppearanceSlot::BodyGear) != 0);
        // The covered helmet leaves the slot and keeps its bag item.
        CHECK(BagHoldsServerItem(*character, 7400));
    }
    CHECK(std::ranges::any_of(swapped.result.clientSends, [](const auto& packet)
                              {
                                  return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorAppearance);
                              }));
}

TEST_CASE("A worn multi-slot armor moves to the bag for a helmet equip", "[map][inventory][map-runtime-inventory]")
{
    using bahamut::map::CharacterAppearanceSlot;

    const EquipmentRequestObservation swapped = RunEquipmentRequest(
        MakeCelata(),
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        0,
        50,
        8,
        7100,
        0,
        std::nullopt,
        std::nullopt,
        { WornEquipment{ 10, MakeHeavyDarksteelArmor() } });

    REQUIRE(swapped.result.Succeeded());
    REQUIRE(swapped.character.has_value());
    REQUIRE(swapped.saved.has_value());
    for (const bahamut::map::CharacterCore* character : { &*swapped.character, &*swapped.saved })
    {
        CHECK(EquippedSlots(*character) == std::vector<std::uint16_t>{ 8 });
        REQUIRE(character->activeEquipment.entries.size() == 1);
        CHECK(character->activeEquipment.entries[0].serverItemId == 7100);
        CHECK(character->appearance.GetId(CharacterAppearanceSlot::HeadGear) != 0);
        CHECK(character->appearance.GetId(CharacterAppearanceSlot::BodyGear) == 0);
        CHECK(BagHoldsServerItem(*character, 7400));
    }
}

TEST_CASE("Multi-slot armor swap needs no spare bag slot", "[map][inventory][map-runtime-inventory]")
{
    // A worn item already occupies its own bag slot, so moving it to the bag
    // takes no room. A full bag changes neither the outcome nor the contents.
    const EquipmentRequestObservation swapped = RunEquipmentRequest(
        MakeHeavyDarksteelArmor(),
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        0,
        50,
        10,
        7100,
        0,
        std::nullopt,
        std::nullopt,
        { WornEquipment{ 8, MakeCelata() } },
        true);

    REQUIRE(swapped.result.Succeeded());
    REQUIRE(swapped.character.has_value());
    REQUIRE(swapped.saved.has_value());
    const std::optional<std::uint16_t> capacity =
        bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageNormal);
    REQUIRE(capacity.has_value());
    for (const bahamut::map::CharacterCore* character : { &*swapped.character, &*swapped.saved })
    {
        CHECK(EquippedSlots(*character) == std::vector<std::uint16_t>{ 10 });
        const bahamut::map::CharacterItemPackage* normal =
            FindCharacterPackage(*character, bahamut::map::kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        CHECK(normal->items.size() == *capacity);
        CHECK(BagHoldsServerItem(*character, 7400));
    }
}

TEST_CASE("A normal body piece leaves the worn helmet", "[map][inventory][map-runtime-inventory]")
{
    const EquipmentRequestObservation equipped = RunEquipmentRequest(
        MakeCuirass(),
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        0,
        50,
        10,
        7100,
        0,
        std::nullopt,
        std::nullopt,
        { WornEquipment{ 8, MakeCelata() } });

    REQUIRE(equipped.result.Succeeded());
    REQUIRE(equipped.character.has_value());
    REQUIRE(equipped.saved.has_value());
    for (const bahamut::map::CharacterCore* character : { &*equipped.character, &*equipped.saved })
    {
        CHECK(EquippedSlots(*character) == std::vector<std::uint16_t>{ 8, 10 });
    }
}

struct EquipmentSetObservation
{
    bahamut::map::EventRuntimeResult           result;
    std::optional<bahamut::map::CharacterCore> character;
    std::optional<bahamut::map::CharacterCore> saved;
    bahamut::map::AirshipInventoryStatus       inventoryStatus = bahamut::map::AirshipInventoryStatus::Current;
    // The live character after TickInventoryReload, for a lost save reply.
    std::optional<bahamut::map::CharacterCore> recovered;
    bahamut::map::AirshipInventoryStatus       reloadedStatus = bahamut::map::AirshipInventoryStatus::Current;
};

enum class EquipmentSetFault
{
    None,
    // The appearance write, the last statement of the transaction, fails.
    FailAppearance,
    // The save lands but its reply is lost.
    LoseCommit
};

// Applies a gear set whose pieces sit in the first bag slots, with `worn`
// pieces already equipped behind them.
static EquipmentSetObservation RunEquipmentSetRequest(
    std::span<const WornEquipment> setPieces,
    std::span<const WornEquipment> worn,
    EquipmentSetFault              fault = EquipmentSetFault::None)
{
    bahamut::map::CharacterCore character = MakeCharacter();
    character.parameters.mainSkill        = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel   = 50;
    character.currentJob                  = bahamut::kNoClassId;
    character.playTime                    = 1;
    character.activeEquipment.classId     = bahamut::ClassId::Gla;
    static_cast<void>(character.classLevels.SetLevelForClassId(bahamut::ClassId::Gla, 50));

    std::vector<std::uint16_t> equipmentSlots;
    std::vector<std::uint16_t> sourceSlots;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId != bahamut::map::kCharacterItemPackageNormal)
        {
            continue;
        }
        std::uint64_t serverItemId = 7100;
        for (const WornEquipment& piece : setPieces)
        {
            package.items.push_back({ serverItemId++, piece.item.itemId, 1, 1 });
            equipmentSlots.push_back(piece.equipSlot);
            sourceSlots.push_back(static_cast<std::uint16_t>(package.items.size() - 1U));
        }
        serverItemId = 7400;
        for (const WornEquipment& piece : worn)
        {
            package.items.push_back({ serverItemId, piece.item.itemId, 1, 1 });
            character.activeEquipment.entries.push_back(
                { piece.equipSlot, serverItemId, piece.item.itemId, package.items.size() - 1U });
            ++serverItemId;
        }
        break;
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    for (const WornEquipment& piece : setPieces)
    {
        luaRuntime.itemDataEntries.push_back(piece.item);
    }
    for (const WornEquipment& piece : worn)
    {
        luaRuntime.itemDataEntries.push_back(piece.item);
    }

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    PrimeLoggedInRuntime(runtime);

    if (fault == EquipmentSetFault::FailAppearance)
    {
        dbInterface.db.onFailureOnce(std::string(bahamut::map::kSaveCharacterEquipmentAppearanceSql), 1);
    }
    else if (fault == EquipmentSetFault::LoseCommit)
    {
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
    }

    EquipmentSetObservation observation;
    observation.result = runtime.Inventory().EquipmentSet(
        0x100,
        0x100,
        equipmentSlots,
        sourceSlots,
        bahamut::map::kCharacterItemPackageNormal);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    if (session != nullptr && session->character.has_value())
    {
        observation.character       = *session->character;
        observation.inventoryStatus = session->airshipInventoryStatus;
    }
    const bahamut::map::CharacterLoadResult reloaded = bahamut::map::LoadCharacterCore(0x100);
    if (reloaded.Succeeded())
    {
        observation.saved = reloaded.character;
    }
    if (fault == EquipmentSetFault::LoseCommit)
    {
        runtime.TickInventoryReload();
        session = runtime.Sessions().GetSession(0x100);
        if (session != nullptr && session->character.has_value())
        {
            observation.recovered      = *session->character;
            observation.reloadedStatus = session->airshipInventoryStatus;
        }
    }
    return observation;
}

TEST_CASE("Gear set with covering armor leaves covered helmet in bag", "[map][inventory][map-runtime-inventory]")
{
    using bahamut::map::CharacterAppearanceSlot;

    // The set holds both the armor and a helmet for a slot the armor covers.
    const std::array setPieces = {
        WornEquipment{ 10, MakeHeavyDarksteelArmor() },
        WornEquipment{ 8, MakeCelata() },
    };
    const EquipmentSetObservation applied = RunEquipmentSetRequest(setPieces, {});

    REQUIRE(applied.result.Succeeded());
    REQUIRE(applied.character.has_value());
    REQUIRE(applied.saved.has_value());
    for (const bahamut::map::CharacterCore* character : { &*applied.character, &*applied.saved })
    {
        CHECK(EquippedSlots(*character) == std::vector<std::uint16_t>{ 10 });
        CHECK(character->appearance.GetId(CharacterAppearanceSlot::HeadGear) == 0);
        CHECK(character->appearance.GetId(CharacterAppearanceSlot::BodyGear) != 0);
        // The covered helmet stays in the bag, unequipped.
        CHECK(BagHoldsServerItem(*character, 7101));
    }
}

TEST_CASE("Gear set armor displaces worn covered helmet", "[map][inventory][map-runtime-inventory]")
{
    const std::array              setPieces = { WornEquipment{ 10, MakeHeavyDarksteelArmor() } };
    const std::array              worn      = { WornEquipment{ 8, MakeCelata() } };
    const EquipmentSetObservation applied   = RunEquipmentSetRequest(setPieces, worn);

    REQUIRE(applied.result.Succeeded());
    REQUIRE(applied.character.has_value());
    REQUIRE(applied.saved.has_value());
    for (const bahamut::map::CharacterCore* character : { &*applied.character, &*applied.saved })
    {
        CHECK(EquippedSlots(*character) == std::vector<std::uint16_t>{ 10 });
        CHECK(BagHoldsServerItem(*character, 7400));
    }
}

// The equip row, the displaced helmet and the appearance are one transaction.
TEST_CASE("Gear set write failure changes no row", "[map][inventory][database][map-runtime-inventory]")
{
    const std::array              setPieces = { WornEquipment{ 10, MakeHeavyDarksteelArmor() } };
    const std::array              worn      = { WornEquipment{ 8, MakeCelata() } };
    const EquipmentSetObservation failed    = RunEquipmentSetRequest(setPieces, worn, EquipmentSetFault::FailAppearance);

    CHECK_FALSE(failed.result.Succeeded());
    CHECK(failed.result.error == bahamut::map::EventRuntimeError::CharacterRepositoryFailed);
    CHECK(failed.inventoryStatus == bahamut::map::AirshipInventoryStatus::Current);
    REQUIRE(failed.character.has_value());
    REQUIRE(failed.saved.has_value());
    for (const bahamut::map::CharacterCore* character : { &*failed.character, &*failed.saved })
    {
        CHECK(EquippedSlots(*character) == std::vector<std::uint16_t>{ 8 });
    }
}

TEST_CASE("Gear set lost save reply holds until reload applies rows", "[map][inventory][database][map-runtime-inventory]")
{
    const std::array              setPieces = { WornEquipment{ 10, MakeHeavyDarksteelArmor() } };
    const std::array              worn      = { WornEquipment{ 8, MakeCelata() } };
    const EquipmentSetObservation lost      = RunEquipmentSetRequest(setPieces, worn, EquipmentSetFault::LoseCommit);

    CHECK_FALSE(lost.result.Succeeded());
    CHECK(lost.result.error == bahamut::map::EventRuntimeError::CharacterRepositoryFailed);
    REQUIRE(lost.character.has_value());
    REQUIRE(lost.saved.has_value());
    REQUIRE(lost.recovered.has_value());
    // The rows hold the new set; the live set stays old and holds.
    CHECK(EquippedSlots(*lost.saved) == std::vector<std::uint16_t>{ 10 });
    CHECK(EquippedSlots(*lost.character) == std::vector<std::uint16_t>{ 8 });
    CHECK(lost.inventoryStatus == bahamut::map::AirshipInventoryStatus::CacheResyncRequired);
    // Reload applies the saved set.
    CHECK(lost.reloadedStatus == bahamut::map::AirshipInventoryStatus::Current);
    CHECK(EquippedSlots(*lost.recovered) == std::vector<std::uint16_t>{ 10 });
}

TEST_CASE("Starter reload leaves slots covered by worn suit empty", "[map][inventory][map-runtime-inventory]")
{
    using namespace bahamut::map;
    CharacterCore character             = MakeCharacter(184);
    character.initialTown               = 3;
    character.tribe                     = 1;
    character.playTime                  = 1;
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = 1;
    character.currentJob                = bahamut::ClassId::Gla;

    // Reindeer Suit (equip point 43) is worn in the body slot and covers the
    // body, legs, hands and feet slots.
    for (CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == kCharacterItemPackageNormal)
        {
            itemPackage.items = {
                CharacterInventoryItem{ 5001, 8040001, 1, 1 },
                CharacterInventoryItem{ 5002, 8060001, 1, 1 },
                CharacterInventoryItem{ 5003, 8032102, 1, 1 },
            };
        }
    }
    character.activeEquipment.classId = bahamut::ClassId::Gla;
    character.activeEquipment.entries.push_back({ 10, 5003, 8032102, std::size_t{ 2 } });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    ZoneRegistry                                              zoneRegistry = MakeZoneRegistry({ 184 });
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.itemDataEntries = {
        MapLuaItemEntry{ .itemId = 4030010, .maxStack = 1, .durability = 87840 },
        MapLuaItemEntry{ .itemId = 8031120, .maxStack = 1, .durability = 25020 },
        MapLuaItemEntry{ .itemId = 8050245, .maxStack = 1, .durability = 11120 },
        MapLuaItemEntry{ .itemId = 8080601, .maxStack = 1, .durability = 11120 },
        MapLuaItemEntry{ .itemId = 8090307, .maxStack = 1, .durability = 18070 },
        MakeCatalogArmorItem(8032102, 43, 1102, 1, 0),
    };
    SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const MapRuntimeResult result = runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    REQUIRE(result.Succeeded());
    const MapSession* session = runtime.Sessions().GetSession(0x100);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const CharacterLoadResult reloaded = LoadCharacterCore(0x100);
    REQUIRE(reloaded.Succeeded());
    REQUIRE(reloaded.character.has_value());
    for (const CharacterCore* loaded : { &*session->character, &*reloaded.character })
    {
        // Legs (12) and feet (14) sit under the suit. The weapon (0), the
        // undershirt (9), the undergarment (11) and the belt (15) are not covered.
        CHECK(EquippedSlots(*loaded) == std::vector<std::uint16_t>{ 0, 9, 10, 11, 15 });
    }
}

TEST_CASE("Class change reconciliation lets the covering piece of a restored set win", "[map][inventory][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character                      = MakeCharacterWithTwoNormalItems();
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = character.classLevels.thm = 30;
    character.classLevels.gla                                       = 50;
    character.playTime                                              = 1;
    character.hotbar.classId                                        = bahamut::ClassId::Thm;
    character.activeEquipment.classId                               = bahamut::ClassId::Thm;
    for (CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == kCharacterItemPackageNormal)
        {
            itemPackage.items.push_back({ 5003, 8032805, 1, 1 });
            itemPackage.items.push_back({ 5004, 8010012, 1, 1 });
        }
    }
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    // The Gladiator's remembered set holds Heavy Darksteel Armor and a helmet
    // in the slot it covers, rows saved before the coverage rule.
    const auto remember = [&](std::uint16_t equipSlot, std::uint64_t serverItemId)
    {
        return bahamut::db::PreparedStmt(
                   "INSERT INTO chara_inventory_equipment (character_id,class_id,equip_slot,item_instance_id) VALUES (?,?,?,?)",
                   character.id,
                   std::uint16_t{ static_cast<std::uint8_t>(bahamut::ClassId::Gla) },
                   equipSlot,
                   serverItemId) != nullptr;
    };
    REQUIRE(remember(10, 5003));
    REQUIRE(remember(8, 5004));

    MapLuaItemEntry sword;
    sword.itemId             = 6001;
    sword.name               = "Test Sword";
    sword.category           = "Sword";
    sword.maxStack           = 1;
    sword.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
    sword.weaponDamagePower  = 10;
    sword.damageIntervalMs   = 2500;
    sword.isEquipment        = true;
    sword.equipmentLevel     = 1;
    sword.compatibility      = 1004;
    sword.equipTribe         = 29;
    sword.graphicWeaponId    = 76;
    sword.graphicEquipmentId = 1;
    sword.graphicVariantId   = 10;
    sword.equipPoint         = 36;

    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.runtimeActionHook = MapLuaHookKind::OnLogin;
    lua.itemDataEntries.push_back(sword);
    lua.itemDataEntries.push_back(MakeHeavyDarksteelArmor());
    lua.itemDataEntries.push_back(MakeCelata());
    MapLuaRuntimeAction equip;
    equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 0;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    lua.runtimeActions        = { equip };

    SeededMapRuntime runtime(zones, lua);
    auto             control = runtime.ProcessSessionBegin({ character.id, true });
    REQUIRE(control.Succeeded());
    const auto login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
    REQUIRE(result.Succeeded());

    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto reloaded = LoadCharacterCore(character.id);
    REQUIRE(reloaded.Succeeded());
    REQUIRE(reloaded.character.has_value());
    for (const CharacterCore* saved : { &*session->character, &*reloaded.character })
    {
        CHECK(saved->parameters.mainSkill == bahamut::ClassId::Gla);
        CHECK(EquippedSlots(*saved) == std::vector<std::uint16_t>{ 0, 10 });
        CHECK(saved->appearance.GetId(CharacterAppearanceSlot::HeadGear) == 0);
        CHECK(saved->appearance.GetId(CharacterAppearanceSlot::BodyGear) != 0);
        CHECK(BagHoldsServerItem(*saved, 5004));
    }
    // The helmet row is deleted from the Gladiator set in the class change's transaction.
    const auto deletes = dbInterface.db.callsMatching(kUnequipCharacterInventoryItemSql);
    REQUIRE(deletes.size() == 1);
    CHECK(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 1) == static_cast<std::uint8_t>(bahamut::ClassId::Gla));
    CHECK(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 2) == 8);
}

TEST_CASE("Class change to a two-handed weapon clears the remembered shield", "[map][inventory][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character                      = MakeCharacterWithTwoNormalItems();
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = character.classLevels.gla = 30;
    character.playTime                                              = 1;
    character.hotbar.classId                                        = bahamut::ClassId::Gla;
    character.activeEquipment.classId                               = bahamut::ClassId::Gla;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    // The Thaumaturge's remembered set wears item 5002 in the shield hand.
    REQUIRE(bahamut::db::PreparedStmt(
                "INSERT INTO chara_inventory_equipment (character_id,class_id,equip_slot,item_instance_id) VALUES (?,?,1,?)",
                character.id,
                std::uint16_t{ static_cast<std::uint8_t>(bahamut::ClassId::Thm) },
                std::uint64_t{ 5002 }) != nullptr);

    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.runtimeActionHook = MapLuaHookKind::OnLogin;
    lua.itemDataEntries.push_back(MakeTwoHandedStaff(6001));
    lua.itemDataEntries.push_back(MakeWarlockBuckler(6002));
    MapLuaRuntimeAction equip;
    equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 0;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    lua.runtimeActions        = { equip };

    SeededMapRuntime runtime(zones, lua);
    auto             control = runtime.ProcessSessionBegin({ character.id, true });
    REQUIRE(control.Succeeded());
    const auto login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
    REQUIRE(result.Succeeded());

    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto reloaded = LoadCharacterCore(character.id);
    REQUIRE(reloaded.Succeeded());
    REQUIRE(reloaded.character.has_value());
    for (const CharacterCore* saved : { &*session->character, &*reloaded.character })
    {
        CHECK(saved->parameters.mainSkill == bahamut::ClassId::Thm);
        REQUIRE(saved->activeEquipment.entries.size() == 1);
        CHECK(saved->activeEquipment.entries[0].equipSlot == 0);
        CHECK(saved->activeEquipment.entries[0].serverItemId == 5001);
        CHECK(saved->appearance.GetId(CharacterAppearanceSlot::OffHand) == 0);
        const CharacterItemPackage* normal = FindCharacterPackage(*saved, kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        CHECK(std::ranges::any_of(normal->items, [](const auto& item)
                                  {
                                      return item.serverItemId == 5002;
                                  }));
    }

    // The shield-hand delete targets the Thaumaturge row and shares the class
    // change's transaction.
    const auto deletes = dbInterface.db.callsMatching(kUnequipCharacterInventoryItemSql);
    REQUIRE(deletes.size() == 1);
    CHECK(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 1) == static_cast<std::uint8_t>(bahamut::ClassId::Thm));
    CHECK(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 2) == 1);
    // Login already wrote an appearance, so search from the class change on.
    const auto& calls       = dbInterface.db.calls();
    const auto  classChange = std::ranges::find_if(calls, [](const auto& call)
                                                   {
                                                      return call.query == kSavePlayerClassJobSql;
                                                   });
    REQUIRE(classChange != calls.end());
    const auto indexOf = [&calls, classChange](std::string_view query)
    {
        return std::find_if(classChange, calls.end(), [query](const auto& call)
                            {
                                return call.query == query;
                            }) -
               calls.begin();
    };
    CHECK(indexOf(kSavePlayerClassJobSql) < indexOf(kUnequipCharacterInventoryItemSql));
    CHECK(indexOf(kUnequipCharacterInventoryItemSql) < indexOf(kSaveCharacterEquipmentAppearanceSql));
    CHECK(indexOf(kSaveCharacterEquipmentAppearanceSql) < indexOf("COMMIT"));
}

// Job-only gear stays in the base class's remembered set, so returning to that
// class restores pieces the class itself cannot wear.
TEST_CASE("Class change sheds restored job-only gear", "[map][inventory][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character                      = MakeCharacterWithTwoNormalItems();
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = character.classLevels.thm = 30;
    character.classLevels.gla                                       = 30;
    character.playTime                                              = 1;
    character.hotbar.classId                                        = bahamut::ClassId::Thm;
    character.activeEquipment.classId                               = bahamut::ClassId::Thm;
    // A job-only buff from the departing class goes with the swap.
    character.statusEffects.push_back(CharacterStatusEffect{ 223227U, 0, 0, 0, 0, 0 });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    // The Gladiator's remembered set wears item 5002, a Paladin-only head piece.
    REQUIRE(bahamut::db::PreparedStmt(
                "INSERT INTO chara_inventory_equipment (character_id,class_id,equip_slot,item_instance_id) VALUES (?,?,8,?)",
                character.id,
                std::uint16_t{ static_cast<std::uint8_t>(bahamut::ClassId::Gla) },
                std::uint64_t{ 5002 }) != nullptr);

    MapLuaItemEntry sword;
    sword.itemId             = 6001;
    sword.name               = "Test Sword";
    sword.category           = "Sword";
    sword.maxStack           = 1;
    sword.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
    sword.weaponDamagePower  = 10;
    sword.damageIntervalMs   = 2500;
    sword.isEquipment        = true;
    sword.equipmentLevel     = 1;
    sword.compatibility      = 1004;
    sword.equipTribe         = 29;
    sword.graphicWeaponId    = 76;
    sword.graphicEquipmentId = 1;
    sword.graphicVariantId   = 10;
    sword.equipPoint         = 36;
    MapLuaItemEntry helm;
    helm.itemId         = 6002;
    helm.name           = "Test Paladin Helm";
    helm.category       = "Normal/StandardItem";
    helm.maxStack       = 1;
    helm.isEquipment    = true;
    helm.equipmentLevel = 1;
    helm.compatibility  = 2120;
    helm.equipTribe     = 29;
    helm.equipPoint     = 9;

    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.runtimeActionHook = MapLuaHookKind::OnLogin;
    lua.itemDataEntries.push_back(sword);
    lua.itemDataEntries.push_back(helm);
    MapLuaRuntimeAction equip;
    equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 0;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    lua.runtimeActions        = { equip };

    SeededMapRuntime runtime(zones, lua);
    // Cleric Stance carries LOSE_ON_CLASS_CHANGE in the status_effects seed.
    StatusEffectCatalog catalog;
    catalog.Add(223227U, { false, 30331 }, AddPolicy::Replace, 8465U);
    runtime.SetStatusEffectCatalog(std::move(catalog));
    auto control = runtime.ProcessSessionBegin({ character.id, true });
    REQUIRE(control.Succeeded());
    const auto login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
    INFO("Thaumaturge to Gladiator with a Paladin-only helm in the Gladiator set");
    REQUIRE(result.Succeeded());

    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto reloaded = LoadCharacterCore(character.id);
    REQUIRE(reloaded.Succeeded());
    REQUIRE(reloaded.character.has_value());
    for (const CharacterCore* saved : { &*session->character, &*reloaded.character })
    {
        CHECK(saved->parameters.mainSkill == bahamut::ClassId::Gla);
        REQUIRE(saved->activeEquipment.entries.size() == 1);
        CHECK(saved->activeEquipment.entries[0].equipSlot == 0);
        CHECK(saved->activeEquipment.entries[0].serverItemId == 5001);
        const CharacterItemPackage* normal = FindCharacterPackage(*saved, kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        CHECK(std::ranges::any_of(normal->items, [](const auto& item)
                                  {
                                      return item.serverItemId == 5002;
                                  }));
    }
    CHECK(std::ranges::none_of(session->character->statusEffects, [](const CharacterStatusEffect& row)
                               {
                                   return row.statusId == 223227U;
                               }));

    // The helm row is deleted from the Gladiator set in the class change's transaction.
    const auto deletes = dbInterface.db.callsMatching(kUnequipCharacterInventoryItemSql);
    REQUIRE(deletes.size() == 1);
    CHECK(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 1) == static_cast<std::uint8_t>(bahamut::ClassId::Gla));
    CHECK(bahamut::tests::harness::CharacterInterfaceDatabase::ParamAt<std::uint16_t>(deletes[0], 2) == 8);
}

// The status_effects LOSE_ON_CLASS_CHANGE flag alone decides what a class change removes.
TEST_CASE("Status loss flags: class change removes flagged statuses only", "[map][inventory][status][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character                      = MakeCharacterWithTwoNormalItems();
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = character.classLevels.thm = 30;
    character.classLevels.gla                                       = 30;
    character.playTime                                              = 1;
    character.hotbar.classId                                        = bahamut::ClassId::Thm;
    character.activeEquipment.classId                               = bahamut::ClassId::Thm;
    // Haste has no class-change flag.
    constexpr std::uint32_t kClericStance = 223227U, kPresenceOfMind = 223116U, kHaste = 223002U;
    for (const std::uint32_t id : { kClericStance, kPresenceOfMind, kHaste })
    {
        character.statusEffects.push_back(CharacterStatusEffect{ id, 0, 0, 0, 0, 0 });
    }
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);

    MapLuaItemEntry sword;
    sword.itemId             = 6001;
    sword.name               = "Test Sword";
    sword.category           = "Sword";
    sword.maxStack           = 1;
    sword.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Gla);
    sword.weaponDamagePower  = 10;
    sword.damageIntervalMs   = 2500;
    sword.isEquipment        = true;
    sword.equipmentLevel     = 1;
    sword.compatibility      = 1004;
    sword.equipTribe         = 29;
    sword.graphicWeaponId    = 76;
    sword.graphicEquipmentId = 1;
    sword.graphicVariantId   = 10;
    sword.equipPoint         = 36;
    MapLuaItemEntry helm;
    helm.itemId         = 6002;
    helm.name           = "Test Paladin Helm";
    helm.category       = "Normal/StandardItem";
    helm.maxStack       = 1;
    helm.isEquipment    = true;
    helm.equipmentLevel = 1;
    helm.compatibility  = 2120;
    helm.equipTribe     = 29;
    helm.equipPoint     = 9;

    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.runtimeActionHook = MapLuaHookKind::OnLogin;
    lua.itemDataEntries.push_back(sword);
    lua.itemDataEntries.push_back(helm);
    MapLuaRuntimeAction equip;
    equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 0;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    lua.runtimeActions        = { equip };

    SeededMapRuntime runtime(zones, lua);
    // Flag words are the status_effects seed values.
    StatusEffectCatalog catalog;
    catalog.Add(kClericStance, { false, 30331 }, AddPolicy::Replace, 8465U);
    catalog.Add(kPresenceOfMind, { false, 30331 }, AddPolicy::Replace, 2825U);
    catalog.Add(kHaste, { false, 30331 }, AddPolicy::Replace, 9U);
    runtime.SetStatusEffectCatalog(std::move(catalog));
    auto control = runtime.ProcessSessionBegin({ character.id, true });
    REQUIRE(control.Succeeded());
    const auto login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    REQUIRE(RunControlThenClientStream(runtime, std::move(control), *bytes).Succeeded());

    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    REQUIRE(session->character->parameters.mainSkill == bahamut::ClassId::Gla);
    const auto held = [&](const std::uint32_t id)
    {
        return std::ranges::any_of(session->character->statusEffects, [id](const CharacterStatusEffect& row)
                                   {
                                       return row.statusId == id;
                                   });
    };
    CHECK_FALSE(held(kClericStance));
    CHECK_FALSE(held(kPresenceOfMind));
    CHECK(held(kHaste));
}

TEST_CASE("Login drops a shield stored with a two-handed main hand", "[map][inventory][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character                      = MakeCharacterWithTwoNormalItems();
    character.parameters.mainSkill      = bahamut::ClassId::Thm;
    character.parameters.mainSkillLevel = 30;
    REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Thm, 30));
    character.activeEquipment.classId = bahamut::ClassId::Thm;
    character.activeEquipment.entries = {
        { 0, 5001, 6001, std::size_t{ 0 } },
        { 1, 5002, 6002, std::size_t{ 1 } }
    };
    // A stale persisted off-hand graphic must not outlive the shield.
    character.appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::OffHand)] =
        PackItemGraphic(5, 1, 0, 0);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    auto                                                      zones = MakeZoneRegistry();
    FakeMapLuaRuntime                                         lua;
    lua.itemDataEntries.push_back(MakeTwoHandedStaff(6001));
    lua.itemDataEntries.push_back(MakeWarlockBuckler(6002));
    SeededMapRuntime runtime(zones, lua);

    const auto result = runtime.ProcessSessionBegin({ character.id, true });
    REQUIRE(result.Succeeded());
    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto reloaded = LoadCharacterCore(character.id);
    REQUIRE(reloaded.Succeeded());
    REQUIRE(reloaded.character.has_value());
    for (const CharacterCore* loaded : { &*session->character, &*reloaded.character })
    {
        REQUIRE(loaded->activeEquipment.entries.size() == 1);
        CHECK(loaded->activeEquipment.entries[0].equipSlot == 0);
        CHECK(loaded->appearance.GetId(CharacterAppearanceSlot::OffHand) == 0);
        CHECK(loaded->appearance.GetId(CharacterAppearanceSlot::MainHand) == PackItemGraphic(76, 1, 10, 0));
        const CharacterItemPackage* normal = FindCharacterPackage(*loaded, kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        CHECK(std::ranges::any_of(normal->items, [](const auto& item)
                                  {
                                      return item.serverItemId == 5002;
                                  }));
    }
    // The removal and the appearance are one write each.
    CHECK(dbInterface.db.callsMatching(kUnequipCharacterInventoryItemSql).size() == 1);
    CHECK(dbInterface.db.callsMatching(kSaveCharacterEquipmentAppearanceSql).size() == 1);
}

TEST_CASE("Mainhand swap leaves an active job and the old class weapon equips again", "[map][map-runtime-inventory]")
{
    const auto makeWeapon = [](std::uint32_t itemId, std::int32_t mainSkill, std::int32_t compatibility, std::int32_t level)
    {
        bahamut::map::MapLuaItemEntry item;
        item.itemId         = itemId;
        item.category       = "Normal/StandardItem";
        item.mainSkill      = mainSkill;
        item.equipPoint     = 37;
        item.equipmentLevel = level;
        item.levelType      = 0;
        item.compatibility  = compatibility;
        item.equipTribe     = 29;
        item.isEquipment    = true;
        return item;
    };
    const bahamut::map::MapLuaItemEntry hora    = makeWeapon(4020001, 2, 2130, 1);
    const bahamut::map::MapLuaItemEntry gladius = makeWeapon(4030002, 3, 2131, 11);

    // Paladin active on Gladiator, then the Pugilist weapon goes on.
    const bool jobActive = GENERATE(false, true);
    CAPTURE(jobActive);
    const EquipmentRequestObservation toPugilist = RunEquipmentRequest(
        hora,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        jobActive ? static_cast<std::uint8_t>(bahamut::ClassId::Pld) : std::uint8_t{ 0 },
        30,
        0);
    REQUIRE(toPugilist.result.Succeeded());
    REQUIRE(toPugilist.character.has_value());
    CHECK(toPugilist.character->parameters.mainSkill == bahamut::ClassId::Pug);
    CHECK(toPugilist.character->currentJob == bahamut::kNoClassId);

    // The Gladiator weapon then equips with no job active and no job command.
    const EquipmentRequestObservation backToGladiator = RunEquipmentRequest(
        gladius,
        static_cast<std::uint8_t>(bahamut::ClassId::Pug),
        0,
        30,
        0);
    REQUIRE(backToGladiator.result.Succeeded());
    REQUIRE(backToGladiator.character.has_value());
    CHECK(backToGladiator.character->parameters.mainSkill == bahamut::ClassId::Gla);
}

TEST_CASE("Equipment request rejects wrong slot and stale instances", "[map][map-runtime-inventory]")
{
    bahamut::map::MapLuaItemEntry surcoat;
    surcoat.itemId         = 8032701;
    surcoat.category       = "Normal/StandardItem";
    surcoat.equipmentLevel = 50;
    surcoat.levelType      = 1;
    surcoat.isEquipment    = true;
    surcoat.compatibility  = 2120;
    surcoat.equipTribe     = 29;
    surcoat.equipPoint     = 11;

    const EquipmentRequestObservation wrongSlot = RunEquipmentRequest(
        surcoat,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        static_cast<std::uint8_t>(bahamut::ClassId::Pld),
        50,
        8);
    REQUIRE_FALSE(wrongSlot.result.Succeeded());
    CHECK(wrongSlot.saves.empty());
    REQUIRE(wrongSlot.character.has_value());
    CHECK(wrongSlot.character->itemPackages[0].items[0].serverItemId == 7100);
    CHECK(wrongSlot.character->activeEquipment.entries.empty());

    const EquipmentRequestObservation forged = RunEquipmentRequest(
        surcoat,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        static_cast<std::uint8_t>(bahamut::ClassId::Pld),
        50,
        10,
        0);
    REQUIRE_FALSE(forged.result.Succeeded());
    CHECK(forged.saves.empty());
    REQUIRE(forged.character.has_value());
    CHECK(forged.character->itemPackages[0].items[0].serverItemId == 0);
    CHECK(forged.character->itemPackages[0].items[0].itemId == 8032701);
    CHECK(forged.character->activeEquipment.entries.empty());

    const EquipmentRequestObservation stale = RunEquipmentRequest(
        surcoat,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        static_cast<std::uint8_t>(bahamut::ClassId::Pld),
        50,
        10,
        7100,
        99);
    REQUIRE_FALSE(stale.result.Succeeded());
    CHECK(stale.saves.empty());
    REQUIRE(stale.character.has_value());
    CHECK(stale.character->itemPackages[0].items[0].serverItemId == 7100);
    CHECK(stale.character->activeEquipment.entries.empty());

    bahamut::map::MapLuaItemEntry tabard;
    tabard.itemId                                     = 8031120;
    tabard.category                                   = "Normal/StandardItem";
    tabard.equipmentLevel                             = 1;
    tabard.isEquipment                                = true;
    tabard.compatibility                              = 1004;
    tabard.equipPoint                                 = 11;
    const EquipmentRequestObservation tabardWrongSlot = RunEquipmentRequest(
        tabard,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        0,
        50,
        8);
    CHECK_FALSE(tabardWrongSlot.result.Succeeded());
    const EquipmentRequestObservation tabardBodySlot = RunEquipmentRequest(
        tabard,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        0,
        50,
        10);
    CHECK(tabardBodySlot.result.Succeeded());

    bahamut::map::MapLuaItemEntry prism;
    prism.itemId                                   = 3020612;
    prism.category                                 = "Normal/CmnGoodStatusItem";
    prism.equipmentLevel                           = 1;
    const EquipmentRequestObservation nonEquipment = RunEquipmentRequest(
        prism,
        static_cast<std::uint8_t>(bahamut::ClassId::Gla),
        0,
        50,
        10);
    CHECK_FALSE(nonEquipment.result.Succeeded());
}

TEST_CASE("Inventory repair is identity-aware and atomic in memory", "[map][map-runtime-inventory]")
{
    auto makeRepairCharacter = []()
    {
        bahamut::map::CharacterCore character = MakeCharacter();
        for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
            {
                bahamut::map::CharacterInventoryItem target;
                target.serverItemId = 7001;
                target.itemId       = 6020004;
                target.quantity     = 1;
                target.quality      = 1;
                target.modifiers.emplace();
                target.modifiers->durability = 100;
                target.modifiers->param1     = 55;
                target.modifiers->materia[0] = 7;
                package.items.push_back(std::move(target));
            }
            else if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
            {
                package.items.push_back({ 9001, 1000001, 500, 1 });
            }
        }
        return character;
    };

    bahamut::map::InventoryRepairRequest request;
    request.targetPackageId    = bahamut::map::kCharacterItemPackageNormal;
    request.targetSlot         = 0;
    request.targetServerItemId = 7001;
    request.targetItemId       = 6020004;
    request.expectedDurability = 100;
    request.targetDurability   = 500;
    request.resourcePackageId  = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    request.resourceItemId     = 1000001;
    request.resourceQuality    = 1;
    request.resourceQuantity   = 100;

    bahamut::map::CharacterCore                  character = makeRepairCharacter();
    const bahamut::map::InventoryOperationResult success =
        bahamut::map::ApplyInventoryRepairTransaction(character, 0x100, request);
    REQUIRE(success.Succeeded());
    REQUIRE(success.stateChanges.size() == 2);
    CHECK(success.stateChanges[0].kind ==
          bahamut::map::ItemChangeKind::UpdateItemDurability);
    CHECK(success.stateChanges[0].expectedDurability == 100);
    CHECK(success.stateChanges[1].kind ==
          bahamut::map::ItemChangeKind::UpdateItemQuantity);
    REQUIRE(character.itemPackages[0].items[0].modifiers.has_value());
    CHECK(character.itemPackages[0].items[0].serverItemId == 7001);
    CHECK(character.itemPackages[0].items[0].modifiers->durability == 500);
    CHECK(character.itemPackages[0].items[0].modifiers->param1 == 55);
    CHECK(character.itemPackages[0].items[0].modifiers->materia[0] == 7);
    CHECK(character.itemPackages[2].items[0].quantity == 400);
    CHECK(HasOpcode(success.clientSends.front(),
                    bahamut::protocol::MapServerOpcode::InventoryBeginChange));
    CHECK(HasOpcode(success.clientSends.back(),
                    bahamut::protocol::MapServerOpcode::InventoryEndChange));

    const bahamut::map::InventoryOperationResult duplicate =
        bahamut::map::ApplyInventoryRepairTransaction(character, 0x100, request);
    CHECK_FALSE(duplicate.Succeeded());
    CHECK(duplicate.error == bahamut::map::InventoryOperationError::StaleRepairTarget);
    CHECK(duplicate.stateChanges.empty());
    CHECK(character.itemPackages[2].items[0].quantity == 400);

    bahamut::map::CharacterCore insufficient = makeRepairCharacter();
    request.resourceQuantity                 = 501;
    const bahamut::map::InventoryOperationResult noFunds =
        bahamut::map::ApplyInventoryRepairTransaction(insufficient, 0x100, request);
    CHECK_FALSE(noFunds.Succeeded());
    CHECK(noFunds.error == bahamut::map::InventoryOperationError::InsufficientResource);
    REQUIRE(insufficient.itemPackages[0].items[0].modifiers.has_value());
    CHECK(insufficient.itemPackages[0].items[0].modifiers->durability == 100);
    CHECK(insufficient.itemPackages[2].items[0].quantity == 500);

    bahamut::map::CharacterCore stale = makeRepairCharacter();
    request.resourceQuantity          = 100;
    request.targetServerItemId        = 7999;
    const bahamut::map::InventoryOperationResult staleIdentity =
        bahamut::map::ApplyInventoryRepairTransaction(stale, 0x100, request);
    CHECK_FALSE(staleIdentity.Succeeded());
    CHECK(staleIdentity.error == bahamut::map::InventoryOperationError::StaleRepairTarget);
    REQUIRE(stale.itemPackages[0].items[0].modifiers.has_value());
    CHECK(stale.itemPackages[0].items[0].modifiers->durability == 100);
    CHECK(stale.itemPackages[2].items[0].quantity == 500);
}

TEST_CASE("Player repair keeps both inventory owners atomic", "[map][inventory][repair][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto owner    = MakeCharacter();
    auto repairer = MakeCharacter();
    owner.id      = 101;
    repairer.id   = 102;
    CharacterInventoryItem item{ 7001, 6020004, 1, 1 };
    item.modifiers        = CharacterItemModifiers{ .durability = 100, .param1 = 55 };
    owner.itemPackages    = { { kCharacterItemPackageNormal, { item } } };
    repairer.itemPackages = { { kCharacterItemPackageNormal, { { 9001, 10001006, 2, 1 } } } };
    InventoryRepairRequest   request{ kCharacterItemPackageNormal, 0, 7001, 6020004, 100, 500, kCharacterItemPackageNormal, 10001006, 1, 1 };
    InventoryOperationResult debit;
    const auto               repaired = ApplyInventoryRepairTransaction(owner, owner.id, request, repairer, debit);
    REQUIRE(repaired.Succeeded());
    REQUIRE(debit.Succeeded());
    CHECK(owner.itemPackages[0].items[0].modifiers->durability == 500);
    CHECK(owner.itemPackages[0].items[0].modifiers->param1 == 55);
    CHECK(repairer.itemPackages[0].items[0].quantity == 1);
    CHECK_FALSE(ApplyInventoryRepairTransaction(owner, owner.id, request, repairer, debit).Succeeded());
    CHECK(repairer.itemPackages[0].items[0].quantity == 1);
    owner.itemPackages[0].items[0].modifiers->durability = 100;
    request.resourceQuantity                             = 2;
    const auto refused                                   = ApplyInventoryRepairTransaction(owner, owner.id, request, repairer, debit);
    CHECK(refused.error == InventoryOperationError::InsufficientResource);
    CHECK(owner.itemPackages[0].items[0].modifiers->durability == 100);
    CHECK(repairer.itemPackages[0].items[0].quantity == 1);
}

TEST_CASE("Bazaar repair planners bind equipment reward and craft eligibility", "[map][inventory][repair][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto owner = MakeCharacter();
    owner.id   = 101;
    owner.activeEquipment.entries.clear();
    CharacterInventoryItem target{ 7001, 6020004, 1, 1 };
    target.modifiers   = CharacterItemModifiers{ .durability = 100 };
    owner.itemPackages = { { kCharacterItemPackageNormal, { target } },
                           { kCharacterItemPackageBazaar, {} },
                           { kCharacterItemPackageCurrencyCrystals, { { 9001, 1000001, 500, 1 } } } };
    PlayerRepairCatalog catalog;
    catalog.item             = { target.itemId, 1, false, false, true };
    catalog.isRepairable     = true;
    catalog.durability       = 500;
    catalog.repairSkill      = bahamut::ClassId::Arm;
    catalog.repairLevel      = 20;
    catalog.materialItemId   = 10001006;
    catalog.materialQuantity = 1;
    const BazaarListingCatalog gil{ 1000001, 999999999, false, false, false };
    CHECK(PlayerRepairCommission(catalog) == 200);
    CHECK_FALSE(PlanBazaarRepairDeal(owner, 0, kCharacterItemPackageCurrencyCrystals, 0, 501, catalog, gil).Succeeded());
    const auto listed = PlanBazaarRepairDeal(owner, 0, kCharacterItemPackageCurrencyCrystals, 0, 100, catalog, gil);
    REQUIRE(listed.Succeeded());
    const auto& escrow = *FindCharacterPackage(listed.copy, kCharacterItemPackageBazaar);
    REQUIRE(escrow.items.size() == 2);
    CHECK(escrow.items[0].dealing->bazaarMode == 30);
    CHECK(escrow.items[1].serverItemId == target.serverItemId);
    const auto withdrawn = PlanBazaarRepairUndeal(listed.copy, 0, catalog.item, gil);
    REQUIRE(withdrawn.Succeeded());
    CHECK(FindCharacterPackage(withdrawn.copy, kCharacterItemPackageBazaar)->items.empty());
    CHECK(FindCharacterPackage(withdrawn.copy, kCharacterItemPackageNormal)->items[0].modifiers->durability == 100);
    auto repairer                 = MakeCharacter();
    repairer.id                   = 102;
    repairer.parameters.mainSkill = bahamut::ClassId::Arm;
    REQUIRE(repairer.classLevels.SetLevelForClassId(bahamut::ClassId::Arm, 20));
    repairer.itemPackages = { { kCharacterItemPackageNormal, { { 8001, 10001006, 2, 1 } } },
                              { kCharacterItemPackageBazaar, {} },
                              { kCharacterItemPackageCurrencyCrystals, { { 8002, 1000001, 10, 1 } } } };
    const auto settled    = PlanBazaarRepairPurchase(listed.copy, repairer, 0, catalog, gil);
    REQUIRE(settled.Succeeded());
    CHECK(FindCharacterPackage(settled.transaction.sellerAfter, kCharacterItemPackageNormal)->items[0].modifiers->durability == 500);
    CHECK(FindCharacterPackage(settled.transaction.buyerAfter, kCharacterItemPackageCurrencyCrystals)->items[0].quantity == 110);
    CHECK_FALSE(PlanBazaarRepairPurchase(settled.transaction.sellerAfter, settled.transaction.buyerAfter, 0, catalog, gil).Succeeded());
    repairer.parameters.mainSkill = bahamut::ClassId::Crp;
    CHECK_FALSE(PlanBazaarRepairPurchase(listed.copy, repairer, 0, catalog, gil).Succeeded());
    repairer.parameters.mainSkill = bahamut::ClassId::Arm;
    REQUIRE(repairer.classLevels.SetLevelForClassId(bahamut::ClassId::Arm, 19));
    CHECK_FALSE(PlanBazaarRepairPurchase(listed.copy, repairer, 0, catalog, gil).Succeeded());
    auto ineligible         = catalog;
    ineligible.isRepairable = false;
    CHECK_FALSE(PlanBazaarRepairDeal(owner, 0, kCharacterItemPackageCurrencyCrystals, 0, 100, ineligible, gil).Succeeded());
    owner.activeEquipment.entries = { { 0, target.serverItemId, target.itemId, std::size_t{ 0 } } };
    CHECK_FALSE(PlanBazaarRepairDeal(owner, 0, kCharacterItemPackageCurrencyCrystals, 0, 100, catalog, gil).Succeeded());
}

TEST_CASE("Bazaar repair attachments survive paired withdrawal compaction", "[map][inventory][repair][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto owner = MakeCharacter();
    owner.id   = 101;
    owner.activeEquipment.entries.clear();
    CharacterInventoryItem first{ 7001, 6020004, 1, 1 };
    first.modifiers     = CharacterItemModifiers{ .durability = 100 };
    auto second         = first;
    second.serverItemId = 7002;
    owner.itemPackages  = { { kCharacterItemPackageNormal, { first, second } },
                            { kCharacterItemPackageBazaar, {} },
                            { kCharacterItemPackageCurrencyCrystals, { { 9001, 1000001, 500, 1 } } } };
    PlayerRepairCatalog catalog;
    catalog.item             = { first.itemId, 1, false, false, true };
    catalog.isRepairable     = true;
    catalog.durability       = 500;
    catalog.repairSkill      = bahamut::ClassId::Arm;
    catalog.materialItemId   = 10001006;
    catalog.materialQuantity = 1;
    const BazaarListingCatalog gil{ 1000001, 999999999, false, false, false };
    const auto                 firstOrder = PlanBazaarRepairDeal(owner, 0, kCharacterItemPackageCurrencyCrystals, 0, 100, catalog, gil);
    REQUIRE(firstOrder.Succeeded());
    const auto secondOrder = PlanBazaarRepairDeal(firstOrder.copy, 0, kCharacterItemPackageCurrencyCrystals, 0, 100, catalog, gil);
    REQUIRE(secondOrder.Succeeded());
    CHECK_FALSE(PlanBazaarUndeal(secondOrder.copy, 0, gil).Succeeded());
    CHECK_FALSE(PlanBazaarUndeal(secondOrder.copy, 1, catalog.item).Succeeded());
    const auto withdrawn = PlanBazaarRepairUndeal(secondOrder.copy, 0, catalog.item, gil);
    REQUIRE(withdrawn.Succeeded());
    const auto* bazaar = FindCharacterPackage(withdrawn.copy, kCharacterItemPackageBazaar);
    REQUIRE(bazaar->items.size() == 2);
    CHECK(bazaar->items[0].dealing->dealingAttached1 == ((std::uint32_t(kCharacterItemPackageBazaar) << 16) | 1));
    CHECK(bazaar->items[1].serverItemId == second.serverItemId);
    const auto final = PlanBazaarRepairUndeal(withdrawn.copy, 0, catalog.item, gil);
    REQUIRE(final.Succeeded());
    CHECK(FindCharacterPackage(final.copy, kCharacterItemPackageBazaar)->items.empty());
    CHECK(FindCharacterPackage(final.copy, kCharacterItemPackageCurrencyCrystals)->items[0].quantity == 500);
}

TEST_CASE("Inventory operations group item package changes", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacterWithTwoNormalItems();
    character.activeEquipment.entries.push_back({ 8,
                                                  5002,
                                                  6002,
                                                  std::size_t{ 1 } });

    bahamut::map::InventoryOperation removeSlot;
    removeSlot.kind      = bahamut::map::InventoryOperationKind::RemoveItemAtSlot;
    removeSlot.packageId = bahamut::map::kCharacterItemPackageNormal;
    removeSlot.quantity  = 2;
    removeSlot.slot      = 0;

    bahamut::map::InventoryOperation addItem;
    addItem.kind      = bahamut::map::InventoryOperationKind::AddItem;
    addItem.packageId = bahamut::map::kCharacterItemPackageNormal;
    addItem.itemId    = 6003;
    addItem.quantity  = 3;
    addItem.quality   = 1;

    const std::array<bahamut::map::InventoryOperation, 2> operations = {
        removeSlot,
        addItem
    };

    bahamut::map::InventoryOperationResult result =
        bahamut::map::ApplyInventoryOperations(character, 0x100, operations);
    const std::size_t secondItemOffset = bahamut::protocol::map::kInventoryItemRecordSize;

    BAHAMUT_REQUIRE(result.Succeeded(), "inventory operation transaction should succeed");
    BAHAMUT_REQUIRE(result.Changed(), "inventory operation transaction should report changes");
    BAHAMUT_REQUIRE(result.clientSends.size() == 9, "inventory operation transaction should refresh equipment links after compaction");

    BAHAMUT_REQUIRE(result.packageUpdates.size() == 1, "inventory operation transaction should update one package");
    BAHAMUT_REQUIRE(result.packageUpdates[0].packageId == bahamut::map::kCharacterItemPackageNormal, "inventory operation transaction should preserve package id");
    BAHAMUT_REQUIRE((result.packageUpdates[0].removedSlots.size() == 1 && result.packageUpdates[0].removedSlots[0] == 1), "inventory operation transaction should remove old tail slot");
    BAHAMUT_REQUIRE(result.stateChanges.size() == 3, "inventory operation transaction should record remove, shift, and add state changes");
    BAHAMUT_REQUIRE(result.stateChanges[0].kind == bahamut::map::ItemChangeKind::RemoveItem, "inventory operation transaction should record removed item");
    BAHAMUT_REQUIRE(result.stateChanges[0].item.serverItemId == 5001, "inventory operation transaction should record removed server item id");
    BAHAMUT_REQUIRE(result.stateChanges[1].kind == bahamut::map::ItemChangeKind::UpdateItemSlot, "inventory operation transaction should record shifted item");
    BAHAMUT_REQUIRE(result.stateChanges[1].item.serverItemId == 5002, "inventory operation transaction should record shifted server item id");
    BAHAMUT_REQUIRE(result.stateChanges[1].slot == 0, "inventory operation transaction should record shifted target slot");
    BAHAMUT_REQUIRE(result.stateChanges[2].kind == bahamut::map::ItemChangeKind::AddItem, "inventory operation transaction should record added item");
    BAHAMUT_REQUIRE(result.stateChanges[2].item.serverItemId == 5003, "inventory operation transaction should allocate runtime item id");
    BAHAMUT_REQUIRE(character.itemPackages[0].items.size() == 2, "inventory operation transaction should mutate package size");
    BAHAMUT_REQUIRE(character.itemPackages[0].items[0].serverItemId == 5002, "inventory operation transaction should shift remaining item");
    BAHAMUT_REQUIRE((character.activeEquipment.entries.size() == 1 && character.activeEquipment.entries[0].serverItemId == 5002 && character.activeEquipment.entries[0].itemId == 6002 && character.activeEquipment.entries[0].normalItemIndex.has_value() && *character.activeEquipment.entries[0].normalItemIndex == 0), "inventory operation transaction should rebind equipment after compaction");
    BAHAMUT_REQUIRE(character.itemPackages[0].items[1].serverItemId == 5003, "inventory operation transaction should append new item");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "inventory operation transaction should begin inventory change");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "inventory operation transaction should begin package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX08), "inventory operation transaction should list updated package once");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[2].payload, secondItemOffset) == 5003, "inventory operation transaction should write added server item id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, secondItemOffset + 0x08) == 3, "inventory operation transaction should write added quantity");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, secondItemOffset + 0x0C) == 6003, "inventory operation transaction should write added item id");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[2].payload, secondItemOffset + 0x10) == 1, "inventory operation transaction should write added slot");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::InventoryRemoveX01), "inventory operation transaction should emit remove slot packet");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::InventorySetEnd), "inventory operation transaction should end package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[5], bahamut::protocol::MapServerOpcode::InventorySetBegin), "inventory operation transaction should begin equipment refresh");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[5].payload, 6) == bahamut::map::kCharacterItemPackageEquipment, "inventory operation transaction should target the equipment package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[6], bahamut::protocol::MapServerOpcode::LinkedItemListX01), "inventory operation transaction should refresh the shifted equipment link");
    BAHAMUT_REQUIRE((ReadUInt16At(result.clientSends[6].payload, 0) == 8 && ReadUInt16At(result.clientSends[6].payload, 2) == 0 && ReadUInt16At(result.clientSends[6].payload, 4) == bahamut::map::kCharacterItemPackageNormal), "inventory operation transaction should bind equipment to its compacted source slot");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[7], bahamut::protocol::MapServerOpcode::InventorySetEnd), "inventory operation transaction should end equipment refresh");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[8], bahamut::protocol::MapServerOpcode::InventoryEndChange), "inventory operation transaction should end inventory change");
}

TEST_CASE("Inventory operations use one envelope for multiple packages", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacter();

    bahamut::map::InventoryOperation addNormal;
    addNormal.kind      = bahamut::map::InventoryOperationKind::AddItem;
    addNormal.packageId = bahamut::map::kCharacterItemPackageNormal;
    addNormal.itemId    = 6001;
    addNormal.quantity  = 1;
    addNormal.quality   = 1;

    bahamut::map::InventoryOperation addCurrency;
    addCurrency.kind      = bahamut::map::InventoryOperationKind::AddItem;
    addCurrency.packageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    addCurrency.itemId    = 1000001;
    addCurrency.quantity  = 50;
    addCurrency.quality   = 1;

    const std::array<bahamut::map::InventoryOperation, 2> operations = {
        addNormal,
        addCurrency
    };

    bahamut::map::InventoryOperationResult result =
        bahamut::map::ApplyInventoryOperations(character, 0x100, operations);

    BAHAMUT_REQUIRE(result.Succeeded(), "multi-package inventory operation should succeed");
    BAHAMUT_REQUIRE(result.clientSends.size() == 8, "multi-package inventory operation should wrap both package updates once");

    BAHAMUT_REQUIRE(result.packageUpdates.size() == 2, "multi-package inventory operation should track both packages");
    BAHAMUT_REQUIRE(result.stateChanges.size() == 2, "multi-package inventory operation should record both added items");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "multi-package inventory operation should begin one inventory change");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "multi-package inventory operation should begin first package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX01), "multi-package inventory operation should list first package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::InventorySetEnd), "multi-package inventory operation should end first package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::InventorySetBegin), "multi-package inventory operation should begin second package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[5], bahamut::protocol::MapServerOpcode::InventoryListX01), "multi-package inventory operation should list second package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[6], bahamut::protocol::MapServerOpcode::InventorySetEnd), "multi-package inventory operation should end second package");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[7], bahamut::protocol::MapServerOpcode::InventoryEndChange), "multi-package inventory operation should end one inventory change");
}

TEST_CASE("Inventory operations stack currency grants", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacter();

    const auto findCurrency =
        [&character]() -> const bahamut::map::CharacterItemPackage*
    {
        for (const bahamut::map::CharacterItemPackage& itemPackage : character.itemPackages)
        {
            if (itemPackage.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
            {
                return &itemPackage;
            }
        }
        return nullptr;
    };

    bahamut::map::InventoryOperation grant;
    grant.kind      = bahamut::map::InventoryOperationKind::AddItem;
    grant.packageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    grant.itemId    = 1000001;
    grant.quantity  = 50;
    grant.quality   = 1;

    bahamut::map::InventoryOperationResult first =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(&grant, 1));

    const bahamut::map::CharacterItemPackage* currency = findCurrency();
    BAHAMUT_REQUIRE(first.Succeeded(), "first currency grant should succeed");
    BAHAMUT_REQUIRE(currency != nullptr, "character should own a currency package");
    BAHAMUT_REQUIRE(currency->items.size() == 1, "first currency grant should create one currency row");
    BAHAMUT_REQUIRE(currency->items[0].quantity == 50, "first currency grant should set the starting balance");

    const std::uint64_t firstServerItemId = currency->items[0].serverItemId;

    grant.quantity = 30;
    bahamut::map::InventoryOperationResult second =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(&grant, 1));

    currency = findCurrency();
    BAHAMUT_REQUIRE(second.Succeeded(), "second currency grant should succeed");
    BAHAMUT_REQUIRE(currency != nullptr, "currency package should still exist");

    BAHAMUT_REQUIRE(currency->items.size() == 1, "a repeated currency grant must accumulate, not stack a duplicate row");
    BAHAMUT_REQUIRE(currency->items[0].quantity == 80, "the currency row should carry the running balance");
    BAHAMUT_REQUIRE(currency->items[0].serverItemId == firstServerItemId, "stacking should reuse the existing currency row, not mint a new server item id");
    BAHAMUT_REQUIRE(second.stateChanges.size() == 1, "stacking should record exactly one state change");
    BAHAMUT_REQUIRE(second.stateChanges[0].kind == bahamut::map::ItemChangeKind::UpdateItemQuantity, "stacking should record an item-quantity update, not an add");
    BAHAMUT_REQUIRE(second.stateChanges[0].item.quantity == 80, "the recorded state change should carry the running balance");
    BAHAMUT_REQUIRE(second.clientSends.size() == 5, "stacking should emit one currency package update envelope");
    BAHAMUT_REQUIRE(HasOpcode(second.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "stacking should begin one inventory change");
    BAHAMUT_REQUIRE(HasOpcode(second.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "stacking should begin the currency package update");
    BAHAMUT_REQUIRE(HasOpcode(second.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX01), "stacking should list the currency package once");
    BAHAMUT_REQUIRE(ReadUInt32At(second.clientSends[2].payload, 0x08) == 80, "the currency ListX01 should carry the running balance");
    BAHAMUT_REQUIRE(ReadUInt32At(second.clientSends[2].payload, 0x0C) == 1000001, "the currency ListX01 should carry the gil item id");
    BAHAMUT_REQUIRE(HasOpcode(second.clientSends[3], bahamut::protocol::MapServerOpcode::InventorySetEnd), "stacking should end the currency package update");
    BAHAMUT_REQUIRE(HasOpcode(second.clientSends[4], bahamut::protocol::MapServerOpcode::InventoryEndChange), "stacking should end one inventory change");
}

TEST_CASE("Inventory operations saturate currency overflow", "[map][map-runtime-inventory]")
{
    constexpr std::uint32_t     maxQuantity = std::numeric_limits<std::uint32_t>::max();
    bahamut::map::CharacterCore character   = MakeCharacter();

    const auto findCurrency =
        [&character]() -> const bahamut::map::CharacterItemPackage*
    {
        for (const bahamut::map::CharacterItemPackage& itemPackage : character.itemPackages)
        {
            if (itemPackage.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
            {
                return &itemPackage;
            }
        }
        return nullptr;
    };

    bahamut::map::InventoryOperation grant;
    grant.kind      = bahamut::map::InventoryOperationKind::AddItem;
    grant.packageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    grant.itemId    = 1000001;
    grant.quality   = 1;
    grant.maxStack  = 999999999;
    grant.quantity  = maxQuantity - 10;

    static_cast<void>(bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&grant, 1)));

    grant.quantity = 50;
    bahamut::map::InventoryOperationResult overflow =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(&grant, 1));

    const bahamut::map::CharacterItemPackage* currency = findCurrency();
    BAHAMUT_REQUIRE(overflow.Succeeded(), "overflowing currency grant should still succeed");
    BAHAMUT_REQUIRE(currency != nullptr, "currency package should exist");
    BAHAMUT_REQUIRE(currency->items.size() == 1, "overflowing grant must retain one currency row");
    BAHAMUT_REQUIRE(currency->items[0].quantity == maxQuantity, "a grant past the uint32 max must saturate, not wrap");
    BAHAMUT_REQUIRE((overflow.stateChanges.size() == 1 && overflow.stateChanges[0].item.quantity == maxQuantity), "the recorded state change should carry the saturated balance");
}

TEST_CASE("Inventory operations removal total does not wrap around", "[map][map-runtime-inventory]")
{
    constexpr std::uint32_t     bigQuantity = 0x90000000u;
    bahamut::map::CharacterCore character   = MakeCharacter();

    bahamut::map::CharacterItemPackage* normal = nullptr;
    for (bahamut::map::CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normal = &itemPackage;
            break;
        }
    }
    BAHAMUT_REQUIRE(normal != nullptr, "character should own a normal item package");

    bahamut::map::CharacterInventoryItem first;
    first.serverItemId = 5001;
    first.itemId       = 6001;
    first.quality      = 0;
    first.quantity     = bigQuantity;

    bahamut::map::CharacterInventoryItem second;
    second.serverItemId = 5002;
    second.itemId       = 6001;
    second.quality      = 0;
    second.quantity     = bigQuantity;
    normal->items       = { first, second };

    bahamut::map::InventoryOperation removal;
    removal.kind      = bahamut::map::InventoryOperationKind::RemoveItem;
    removal.packageId = bahamut::map::kCharacterItemPackageNormal;
    removal.itemId    = 6001;
    removal.quality   = 0;
    removal.quantity  = 0xF0000000u;

    bahamut::map::InventoryOperationResult result =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(&removal, 1));

    std::uint64_t remainingTotal = 0;
    for (const bahamut::map::CharacterInventoryItem& item : normal->items)
    {
        if (item.itemId == 6001 && item.quality == 0)
        {
            remainingTotal += item.quantity;
        }
    }

    BAHAMUT_REQUIRE(result.Succeeded(), "removal spanning two large stacks should succeed");
    BAHAMUT_REQUIRE(remainingTotal == 0x30000000ULL, "removal must total stacks in 64 bits so a summed balance cannot wrap");
}

TEST_CASE("Inventory operations use the generated server item ID floor", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character    = MakeCharacter();
    character.nextGeneratedServerItemIdFloor = 0x100000000ULL;

    bahamut::map::InventoryOperation addItem;
    addItem.kind      = bahamut::map::InventoryOperationKind::AddItem;
    addItem.packageId = bahamut::map::kCharacterItemPackageNormal;
    addItem.itemId    = 6001;
    addItem.quantity  = 1;
    addItem.quality   = 1;

    bahamut::map::InventoryOperationResult result =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(&addItem, 1));

    BAHAMUT_REQUIRE(result.Succeeded(), "inventory operation should honor generated id floor");
    BAHAMUT_REQUIRE(result.stateChanges.size() == 1, "inventory operation should record generated item state");

    BAHAMUT_REQUIRE(result.stateChanges[0].item.serverItemId == 0x100000000ULL, "inventory operation should allocate from generated id floor");
    BAHAMUT_REQUIRE(character.itemPackages[0].items.size() == 1, "inventory operation should append item from generated id floor");
    BAHAMUT_REQUIRE(character.itemPackages[0].items[0].serverItemId == 0x100000000ULL, "inventory operation should retain generated id floor in character state");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[2].payload, 0) == 0x100000000ULL, "inventory operation should send generated id floor to client");
}

TEST_CASE("Inventory operations do not reuse a generated server item ID", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character    = MakeCharacter();
    character.nextGeneratedServerItemIdFloor = 0x100000000ULL;

    bahamut::map::InventoryOperation addItem;
    addItem.kind      = bahamut::map::InventoryOperationKind::AddItem;
    addItem.packageId = bahamut::map::kCharacterItemPackageNormal;
    addItem.itemId    = 6001;
    addItem.quantity  = 1;
    addItem.quality   = 1;

    static_cast<void>(bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&addItem, 1)));
    const std::uint64_t firstId = character.itemPackages[0].items[0].serverItemId;

    bahamut::map::InventoryOperation removeItem;
    removeItem.kind      = bahamut::map::InventoryOperationKind::RemoveItemAtSlot;
    removeItem.packageId = bahamut::map::kCharacterItemPackageNormal;
    removeItem.quantity  = 1;
    removeItem.slot      = 0;

    static_cast<void>(bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&removeItem, 1)));

    BAHAMUT_REQUIRE(character.itemPackages[0].items.empty(), "removing the only item should empty the package");

    static_cast<void>(bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&addItem, 1)));
    const std::uint64_t secondId = character.itemPackages[0].items[0].serverItemId;

    BAHAMUT_REQUIRE(firstId == 0x100000000ULL, "first add should allocate from the generated id floor");
    BAHAMUT_REQUIRE(secondId == firstId + 1, "a re-add after removing the max item must not reuse the freed id");
}

TEST_CASE("Inventory operations leave a no-op silent", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacterWithTwoNormalItems();

    bahamut::map::InventoryOperation removeMissing;
    removeMissing.kind      = bahamut::map::InventoryOperationKind::RemoveItem;
    removeMissing.packageId = bahamut::map::kCharacterItemPackageNormal;
    removeMissing.itemId    = 9999;
    removeMissing.quantity  = 1;
    removeMissing.quality   = 1;

    bahamut::map::InventoryOperationResult result =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(&removeMissing, 1));

    BAHAMUT_REQUIRE(result.Succeeded(), "noop inventory operation should succeed");
    BAHAMUT_REQUIRE(!result.Changed(), "noop inventory operation should report unchanged");
    BAHAMUT_REQUIRE(result.packageUpdates.empty(), "noop inventory operation should not update packages");
    BAHAMUT_REQUIRE(result.stateChanges.empty(), "noop inventory operation should not record changes");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "noop inventory operation should not send packets");
    BAHAMUT_REQUIRE(character.itemPackages[0].items.size() == 2, "noop inventory operation should keep package state");
}

TEST_CASE("Inventory operations treat removing a missing slot as a no-op", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacterWithTwoNormalItems();

    bahamut::map::InventoryOperation removeSlot;
    removeSlot.kind      = bahamut::map::InventoryOperationKind::RemoveItemAtSlot;
    removeSlot.packageId = bahamut::map::kCharacterItemPackageNormal;
    removeSlot.slot      = 9;
    removeSlot.quantity  = 1;

    bahamut::map::InventoryOperationResult result =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(&removeSlot, 1));

    BAHAMUT_REQUIRE(result.Succeeded(), "missing slot inventory operation should succeed");
    BAHAMUT_REQUIRE(!result.Changed(), "missing slot inventory operation should stay unchanged");
    BAHAMUT_REQUIRE(result.stateChanges.empty(), "missing slot inventory operation should not persist changes");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "missing slot inventory operation should not send packets");
    BAHAMUT_REQUIRE(character.itemPackages[0].items.size() == 2, "missing slot inventory operation should keep package state");
}

TEST_CASE("Inventory operations remove the item when a slot removal exceeds its quantity", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacterWithTwoNormalItems();

    bahamut::map::InventoryOperation removeSlot;
    removeSlot.kind      = bahamut::map::InventoryOperationKind::RemoveItemAtSlot;
    removeSlot.packageId = bahamut::map::kCharacterItemPackageNormal;
    removeSlot.slot      = 0;
    removeSlot.quantity  = 99;

    bahamut::map::InventoryOperationResult result =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(&removeSlot, 1));

    BAHAMUT_REQUIRE(result.Succeeded(), "over-quantity slot operation should succeed");
    BAHAMUT_REQUIRE(result.Changed(), "over-quantity slot operation should remove item");
    BAHAMUT_REQUIRE(character.itemPackages[0].items.size() == 1, "over-quantity slot operation should shrink package");
    BAHAMUT_REQUIRE(character.itemPackages[0].items[0].serverItemId == 5002, "over-quantity slot operation should shift tail item");
    BAHAMUT_REQUIRE(result.stateChanges.size() == 2, "over-quantity slot operation should persist remove and shift");
    BAHAMUT_REQUIRE(result.stateChanges[0].kind == bahamut::map::ItemChangeKind::RemoveItem, "over-quantity slot operation should persist remove");
    BAHAMUT_REQUIRE(result.stateChanges[0].item.serverItemId == 5001, "over-quantity slot operation should remove requested slot item");
    BAHAMUT_REQUIRE(result.stateChanges[1].kind == bahamut::map::ItemChangeKind::UpdateItemSlot, "over-quantity slot operation should persist shifted slot");
    BAHAMUT_REQUIRE(result.packageUpdates.size() == 1, "over-quantity slot operation should update one package");
    BAHAMUT_REQUIRE(result.packageUpdates[0].removedSlots.size() == 1, "over-quantity slot operation should remove old tail slot");
    BAHAMUT_REQUIRE(result.packageUpdates[0].removedSlots[0] == 1, "over-quantity slot operation should clear old tail index");
}

TEST_CASE("Craft inventory operations partially consume an exact stack", "[map][map-runtime-inventory]")
{
    constexpr std::uint64_t             kServerItemId = 9007199254741001ULL;
    bahamut::map::CharacterCore         character     = MakeCharacter();
    bahamut::map::CharacterItemPackage* normal        = nullptr;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normal = &package;
            break;
        }
    }
    BAHAMUT_REQUIRE(normal != nullptr, "normal package should exist for craft batch test");

    normal->items.push_back({ kServerItemId, 6001, 5, 2 });
    const bahamut::map::CharacterCore               original = character;
    std::array<bahamut::map::InventoryOperation, 2> operations{};
    operations[0].kind         = bahamut::map::InventoryOperationKind::RemoveItemAtSlot;
    operations[0].packageId    = bahamut::map::kCharacterItemPackageNormal;
    operations[0].itemId       = 6001;
    operations[0].quantity     = 2;
    operations[0].quality      = 2;
    operations[0].slot         = 0;
    operations[0].serverItemId = kServerItemId;
    operations[1].kind         = bahamut::map::InventoryOperationKind::AddItem;
    operations[1].packageId    = bahamut::map::kCharacterItemPackageNormal;
    operations[1].itemId       = 6002;
    operations[1].quantity     = 1;
    operations[1].quality      = 1;
    operations[1].maxStack     = 99;

    const bahamut::map::InventoryOperationResult result =
        bahamut::map::ApplyCraftInventoryOperations(
            character, character.id, operations);
    const bahamut::map::CharacterItemPackage* updated =
        FindCharacterPackage(character, bahamut::map::kCharacterItemPackageNormal);
    BAHAMUT_REQUIRE(result.Succeeded(), "craft batch should accept a partial exact-stack debit");
    BAHAMUT_REQUIRE((updated != nullptr && updated->items.size() == 2), "partial exact-stack debit should retain the stack and add the output");
    const bool hasOutput = updated != nullptr &&
                           std::any_of(updated->items.begin(), updated->items.end(), [](const bahamut::map::CharacterInventoryItem& item)
                                       {
                                           return item.itemId == 6002;
                                       });
    BAHAMUT_REQUIRE((updated != nullptr && updated->items[0].serverItemId == kServerItemId && updated->items[0].quantity == 3 && updated->items[0].quality == 2), "partial debit should retain the selected exact stack identity, quantity, and quality");
    BAHAMUT_REQUIRE(hasOutput, "craft batch should create its output item");

    bahamut::map::CharacterCore stale = original;
    operations[0].quality             = 1;
    const bahamut::map::InventoryOperationResult staleResult =
        bahamut::map::ApplyCraftInventoryOperations(
            stale, stale.id, operations);
    const bahamut::map::CharacterItemPackage* stalePackage =
        FindCharacterPackage(stale, bahamut::map::kCharacterItemPackageNormal);
    BAHAMUT_REQUIRE(staleResult.error == bahamut::map::InventoryOperationError::InvalidOperation, "craft batch should reject a stale selected quality");
    BAHAMUT_REQUIRE((stalePackage != nullptr && stalePackage->items.size() == 1 && stalePackage->items[0].serverItemId == kServerItemId && stalePackage->items[0].quantity == 5 && stalePackage->items[0].quality == 2), "stale selected quality should leave the entire inventory unchanged");

    bahamut::map::CharacterCore zeroQuality = original;
    for (auto& package : zeroQuality.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items[0].quality = 0;
        }
    }
    const auto zeroQualityOriginal = zeroQuality;
    operations[0].quality          = 0;
    const auto zeroQualityResult   = bahamut::map::ApplyCraftInventoryOperations(
        zeroQuality, zeroQuality.id, operations);
    const auto* zeroQualityPackage = FindCharacterPackage(
        zeroQuality, bahamut::map::kCharacterItemPackageNormal);
    BAHAMUT_REQUIRE((zeroQualityResult.Succeeded() && zeroQualityPackage != nullptr && zeroQualityPackage->items.size() == 2 && zeroQualityPackage->items[0].quantity == 3 && zeroQualityPackage->items[0].quality == 0), "craft batch should partially debit an existing zero-quality material without normalizing it");
    auto invalidOutput             = zeroQualityOriginal;
    operations[1].quality          = 0;
    const auto invalidOutputResult = bahamut::map::ApplyCraftInventoryOperations(
        invalidOutput, invalidOutput.id, operations);
    const auto* unchanged = FindCharacterPackage(
        invalidOutput, bahamut::map::kCharacterItemPackageNormal);
    BAHAMUT_REQUIRE((invalidOutputResult.error == bahamut::map::InventoryOperationError::InvalidOperation && unchanged != nullptr && unchanged->items.size() == 1 && unchanged->items[0].quantity == 5), "allowing zero-quality exact debits must not permit zero-quality outputs or partial consumption");
}

TEST_CASE("craft batch adds a supplied output without a debit", "[map][inventory][craft][map-runtime-inventory]")
{
    std::array<bahamut::map::InventoryOperation, 1> operations{};
    operations[0].kind      = bahamut::map::InventoryOperationKind::AddItem;
    operations[0].packageId = bahamut::map::kCharacterItemPackageNormal;
    operations[0].itemId    = 6002;
    operations[0].quantity  = 3;
    operations[0].quality   = 1;
    operations[0].maxStack  = 99;

    bahamut::map::CharacterCore owned   = MakeCharacter();
    const auto                  before  = FindCharacterPackage(owned, bahamut::map::kCharacterItemPackageNormal)->items.size();
    const auto                  refused = bahamut::map::ApplyCraftInventoryOperations(owned, owned.id, operations);
    CHECK(refused.error == bahamut::map::InventoryOperationError::InvalidOperation);
    CHECK(FindCharacterPackage(owned, bahamut::map::kCharacterItemPackageNormal)->items.size() == before);

    bahamut::map::CharacterCore supplied = MakeCharacter();
    const auto                  added    = bahamut::map::ApplyCraftInventoryOperations(supplied, supplied.id, operations, true);
    REQUIRE(added.Succeeded());
    const auto* normal = FindCharacterPackage(supplied, bahamut::map::kCharacterItemPackageNormal);
    REQUIRE(normal != nullptr);
    CHECK(std::count_if(normal->items.begin(), normal->items.end(), [](const auto& item)
                        {
                            return item.itemId == 6002 && item.quantity == 3 && item.quality == 1;
                        }) == 1);
}

TEST_CASE("Inventory operations merge a normal stack and spill the remainder", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore         character = MakeCharacter();
    bahamut::map::CharacterItemPackage* normal    = nullptr;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normal = &package;
            break;
        }
    }
    BAHAMUT_REQUIRE(normal != nullptr, "normal package should exist for merge test");

    normal->items.push_back({ 5001, 6001, 9, 1 });
    bahamut::map::InventoryOperation add;
    add.packageId = bahamut::map::kCharacterItemPackageNormal;
    add.itemId    = 6001;
    add.quantity  = 12;
    add.quality   = 1;
    add.maxStack  = 10;

    const auto result = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&add, 1));
    normal = nullptr;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normal = &package;
            break;
        }
    }
    BAHAMUT_REQUIRE(result.Succeeded(), "normal merge/spill should succeed");
    BAHAMUT_REQUIRE((normal != nullptr && normal->items.size() == 3), "normal merge/spill should create two rows");
    BAHAMUT_REQUIRE((normal != nullptr && normal->items[0].quantity == 10 && normal->items[1].quantity == 10 && normal->items[2].quantity == 1), "normal merge/spill should fill matching row then spill in max stacks");
    BAHAMUT_REQUIRE(result.stateChanges.size() == 3, "normal merge/spill should persist merge and spill rows");
    BAHAMUT_REQUIRE((!result.clientSends.empty() && HasOpcode(result.clientSends.front(), bahamut::protocol::MapServerOpcode::InventoryBeginChange)), "normal merge/spill should begin the inventory envelope");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends.back(), bahamut::protocol::MapServerOpcode::InventoryEndChange), "normal merge/spill should end the inventory envelope");
}

TEST_CASE("Inventory operations roll back a merge when the package is full", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character      = MakeCharacter();
    character.nextGeneratedServerItemIdFloor   = 9000;
    bahamut::map::CharacterItemPackage* normal = nullptr;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normal = &package;
            break;
        }
    }
    BAHAMUT_REQUIRE(normal != nullptr, "normal package should exist for rollback test");
    normal->items.push_back({ 5001, 6001, 9, 1 });
    const std::uint16_t capacity = bahamut::map::GetCharacterItemPackageCapacity(
                                       bahamut::map::kCharacterItemPackageNormal)
                                       .value_or(0);
    for (std::uint32_t index = 0; index + 1 < capacity; ++index)
    {
        normal->items.push_back({ 6000 + index, 7000 + index, 1, 1 });
    }

    bahamut::map::InventoryOperation add;
    add.packageId     = bahamut::map::kCharacterItemPackageNormal;
    add.itemId        = 6001;
    add.quantity      = 2;
    add.quality       = 1;
    add.maxStack      = 10;
    const auto result = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&add, 1));
    normal = nullptr;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normal = &package;
            break;
        }
    }
    BAHAMUT_REQUIRE((!result.Succeeded() && result.error == bahamut::map::InventoryOperationError::Full), "normal add with no spill room should report Full");
    BAHAMUT_REQUIRE((normal != nullptr && normal->items[0].quantity == 9 && normal->items.size() == capacity), "Full should roll back a possible merge");
    BAHAMUT_REQUIRE(character.nextGeneratedServerItemIdFloor == 9000, "Full should roll back generated id floor");
    BAHAMUT_REQUIRE((result.stateChanges.empty() && result.packageUpdates.empty() && result.clientSends.empty()), "Full should clear operation outputs");
}

TEST_CASE("Inventory operations keep key item grants idempotent and refuse when full", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore         character = MakeCharacter();
    bahamut::map::CharacterItemPackage* keys      = nullptr;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageKeyItems)
        {
            keys = &package;
            break;
        }
    }
    BAHAMUT_REQUIRE(keys != nullptr, "key item package should exist");
    keys->items.push_back({ 5001, 9001, 1, 7 });
    bahamut::map::InventoryOperation duplicate;
    duplicate.packageId  = bahamut::map::kCharacterItemPackageKeyItems;
    duplicate.itemId     = 9001;
    duplicate.quantity   = 5;
    duplicate.quality    = 2;
    auto duplicateResult = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&duplicate, 1));
    const bool duplicateOk = duplicateResult.Succeeded() && !duplicateResult.Changed() && keys->items.size() == 1;

    const std::uint16_t capacity = bahamut::map::GetCharacterItemPackageCapacity(
                                       bahamut::map::kCharacterItemPackageKeyItems)
                                       .value_or(0);
    keys->items.resize(capacity);
    auto duplicateAtCapacity = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&duplicate, 1));
    bahamut::map::InventoryOperation newKey = duplicate;
    newKey.itemId                           = 9002;
    auto fullResult                         = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&newKey, 1));
    keys = nullptr;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageKeyItems)
        {
            keys = &package;
            break;
        }
    }
    BAHAMUT_REQUIRE(duplicateOk, "duplicate key item should be an idempotent success");
    BAHAMUT_REQUIRE((duplicateAtCapacity.Succeeded() && !duplicateAtCapacity.Changed()), "duplicate key item should remain idempotent at capacity");
    BAHAMUT_REQUIRE((!fullResult.Succeeded() && fullResult.error == bahamut::map::InventoryOperationError::Full), "new key item at capacity should report Full");
}

TEST_CASE("Inventory operations reject a unique duplicate", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore      rareCharacter = MakeCharacterWithItemPackage();
    bahamut::map::InventoryOperation rareAdd;
    rareAdd.packageId     = bahamut::map::kCharacterItemPackageNormal;
    rareAdd.itemId        = 6001;
    rareAdd.quantity      = 1;
    rareAdd.quality       = 2;
    rareAdd.maxStack      = 1;
    rareAdd.isRare        = true;
    const auto rareResult = bahamut::map::ApplyInventoryOperations(
        rareCharacter,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&rareAdd, 1));

    bahamut::map::CharacterCore      exclusiveCharacter = MakeCharacterWithItemPackage();
    bahamut::map::InventoryOperation exclusiveAdd;
    exclusiveAdd.packageId     = bahamut::map::kCharacterItemPackageNormal;
    exclusiveAdd.itemId        = 6001;
    exclusiveAdd.quantity      = 5;
    exclusiveAdd.quality       = 0;
    exclusiveAdd.maxStack      = 99;
    exclusiveAdd.isExclusive   = true;
    const auto exclusiveResult = bahamut::map::ApplyInventoryOperations(
        exclusiveCharacter,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&exclusiveAdd, 1));

    BAHAMUT_REQUIRE((!rareResult.Succeeded() && rareResult.error == bahamut::map::InventoryOperationError::AlreadyHasUnique && rareCharacter.itemPackages[0].items.size() == 1 && rareResult.stateChanges.empty()), "rare duplicate should report AlreadyHasUnique");
    BAHAMUT_REQUIRE((exclusiveResult.Succeeded() && exclusiveCharacter.itemPackages[0].items.size() == 1 && exclusiveCharacter.itemPackages[0].items[0].quantity == 6), "exclusive non-rare duplicate should merge into its existing stack");
}

TEST_CASE("Inventory operations merge currency at capacity", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore         character = MakeCharacter();
    bahamut::map::CharacterItemPackage* currency  = nullptr;
    for (bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
        {
            currency = &package;
            break;
        }
    }
    BAHAMUT_REQUIRE(currency != nullptr, "currency package should exist");
    const std::uint16_t capacity = bahamut::map::GetCharacterItemPackageCapacity(
                                       bahamut::map::kCharacterItemPackageCurrencyCrystals)
                                       .value_or(0);
    currency->items.resize(capacity);
    currency->items[0] = { 5001, 1000001, 20, 1 };
    bahamut::map::InventoryOperation add;
    add.packageId     = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    add.itemId        = 1000001;
    add.quantity      = 5;
    add.quality       = 1;
    const auto result = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&add, 1));
    const bool                       mergedAtCapacity = currency->items[0].quantity == 25 &&
                                                        currency->items.size() == capacity;
    bahamut::map::InventoryOperation newCurrency      = add;
    newCurrency.itemId                                = 1000002;
    const auto full                                   = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&newCurrency, 1));
    BAHAMUT_REQUIRE(result.Succeeded(), "existing currency at capacity should merge");
    BAHAMUT_REQUIRE(mergedAtCapacity, "currency merge should bypass capacity only for matching row");
    BAHAMUT_REQUIRE((!full.Succeeded() && full.error == bahamut::map::InventoryOperationError::Full), "new currency key at capacity should report Full");
}

TEST_CASE("Inventory operations attach an exact item", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacter();

    bahamut::map::InventoryOperation operation;
    operation.packageId = bahamut::map::kCharacterItemPackageNormal;
    operation.itemId    = 7001;
    operation.quantity  = 1;
    operation.quality   = 3;
    operation.exactItem = bahamut::map::CharacterInventoryItem{
        .serverItemId = 9001,
        .itemId       = 7001,
        .quantity     = 1,
        .quality      = 3,
        .modifiers    = bahamut::map::CharacterItemModifiers{ .durability = 777 }
    };

    const auto result = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&operation, 1));
    const auto duplicate = bahamut::map::ApplyInventoryOperations(
        character,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&operation, 1));

    bahamut::map::CharacterCore      rareCharacter = MakeCharacterWithItemPackage();
    bahamut::map::InventoryOperation rareMutation;
    rareMutation.packageId = bahamut::map::kCharacterItemPackageNormal;
    rareMutation.itemId    = 6001;
    rareMutation.quantity  = 1;
    rareMutation.quality   = 0;
    rareMutation.maxStack  = 1;
    rareMutation.isRare    = true;
    rareMutation.exactItem = bahamut::map::CharacterInventoryItem{
        .serverItemId = 9002,
        .itemId       = 6001,
        .quantity     = 1,
        .quality      = 0,
    };
    const auto rareDuplicate = bahamut::map::ApplyInventoryOperations(
        rareCharacter,
        0x100,
        std::span<const bahamut::map::InventoryOperation>(&rareMutation, 1));

    const bahamut::map::CharacterItemPackage* normal = nullptr;
    for (const bahamut::map::CharacterItemPackage& package : character.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normal = &package;
            break;
        }
    }

    BAHAMUT_REQUIRE((result.Succeeded() && normal != nullptr && normal->items.size() == 1), "exact item attach should add one destination row");
    BAHAMUT_REQUIRE((normal->items[0].serverItemId == 9001 && normal->items[0].itemId == 7001 && normal->items[0].quantity == 1 && normal->items[0].modifiers.has_value() && normal->items[0].modifiers->durability == 777), "exact item attach should preserve identity and modifiers");
    BAHAMUT_REQUIRE((result.stateChanges.size() == 1 && result.stateChanges[0].kind == bahamut::map::ItemChangeKind::AttachItem), "exact item attach should emit an attach persistence change");
    BAHAMUT_REQUIRE((!duplicate.Succeeded() && duplicate.error == bahamut::map::InventoryOperationError::AlreadyHasUnique && normal->items.size() == 1), "exact item attach should reject duplicate destination custody");
    BAHAMUT_REQUIRE((!rareDuplicate.Succeeded() && rareDuplicate.error == bahamut::map::InventoryOperationError::AlreadyHasUnique && rareCharacter.itemPackages[0].items.size() == 1 && rareDuplicate.stateChanges.empty()), "exact rare item attach should reject a duplicate item id");
}

TEST_CASE("Inventory operations roll back on a mid-batch failure", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacter();

    bahamut::map::InventoryOperation goodGrant;
    goodGrant.kind      = bahamut::map::InventoryOperationKind::AddItem;
    goodGrant.packageId = bahamut::map::kCharacterItemPackageNormal;
    goodGrant.itemId    = 6001;
    goodGrant.quantity  = 1;
    goodGrant.quality   = 1;

    bahamut::map::InventoryOperation badGrant = goodGrant;
    badGrant.itemId                           = 6002;
    badGrant.quality                          = 256;

    const std::array<bahamut::map::InventoryOperation, 2> batch = { goodGrant, badGrant };
    bahamut::map::InventoryOperationResult                result =
        bahamut::map::ApplyInventoryOperations(
            character,
            0x100,
            std::span<const bahamut::map::InventoryOperation>(batch.data(), batch.size()));

    const bahamut::map::CharacterItemPackage* normal = nullptr;
    for (const bahamut::map::CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            normal = &itemPackage;
            break;
        }
    }

    BAHAMUT_REQUIRE(!result.Succeeded(), "a mid-batch failure should not succeed");
    BAHAMUT_REQUIRE(result.error == bahamut::map::InventoryOperationError::InvalidQuality, "the failure should carry the validation error");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "a failed transaction should send no packets");
    BAHAMUT_REQUIRE((normal != nullptr && normal->items.empty()), "a failed transaction should roll the first operation back off the character");
}

TEST_CASE("Login runtime routes Lua item package remove slot action", "[map][map-runtime-inventory]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithTwoNormalItems());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction removeSlot;
    removeSlot.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot;
    removeSlot.itemPackageId = bahamut::map::kCharacterItemPackageNormal;
    removeSlot.inventorySlot = 0;
    removeSlot.quantity      = 2;

    luaRuntime.runtimeActions = { removeSlot };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua item package setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua item package stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua item package stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 6, "login Lua item package remove slot should send update envelope");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "login Lua item package remove slot should begin inventory change");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "login Lua item package remove slot should begin package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX01), "login Lua item package remove slot should list shifted item");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[2].payload, 0x00) == 5002, "login Lua item package remove slot should keep shifted server item id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x08) == 1, "login Lua item package remove slot should keep shifted quantity");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x0C) == 6002, "login Lua item package remove slot should keep shifted item id");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[2].payload, 0x10) == 0, "login Lua item package remove slot should rewrite shifted slot");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::InventoryRemoveX01), "login Lua item package remove slot should remove old tail slot");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[3].payload, 0x00) == 1, "login Lua item package remove slot should remove old tail index");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::InventorySetEnd), "login Lua item package remove slot should end package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[5], bahamut::protocol::MapServerOpcode::InventoryEndChange), "login Lua item package remove slot should end inventory change");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua item package remove slot should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items.size() == 1), "login Lua item package remove slot should update package state");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items[0].serverItemId == 5002), "login Lua item package remove slot should retain shifted item state");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == 2, "login Lua item package remove slot should persist remove and shift");
    BAHAMUT_REQUIRE((SavedItemChangeCalls(characterInterface.db).size() == 2 && SavedItemChangeCalls(characterInterface.db)[0].characterId == 0x100), "login Lua item package remove slot should persist against session character");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].kind == bahamut::map::ItemChangeKind::RemoveItem, "login Lua item package remove slot should persist removed item");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.serverItemId == 5001, "login Lua item package remove slot should persist removed server item id");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].kind == bahamut::map::ItemChangeKind::UpdateItemSlot, "login Lua item package remove slot should persist shifted slot");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].slot == 0, "login Lua item package remove slot should persist shifted slot index");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].item.serverItemId == 5002, "login Lua item package remove slot should persist shifted server item id");
}

TEST_CASE("Login runtime routes Lua item package remove item action", "[map][map-runtime-inventory]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithTwoNormalItems());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction removeItem;
    removeItem.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItem;
    removeItem.itemPackageId = bahamut::map::kCharacterItemPackageNormal;
    removeItem.itemId        = 6001;
    removeItem.quantity      = 1;
    removeItem.quality       = 1;

    luaRuntime.runtimeActions = { removeItem };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua item remove setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua item remove stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua item remove stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 5, "login Lua item remove should send update envelope");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "login Lua item remove should begin inventory change");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "login Lua item remove should begin package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX08), "login Lua item remove should list updated package");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[2].payload, 0x00) == 5001, "login Lua item remove should keep first server item id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x08) == 1, "login Lua item remove should reduce first stack quantity");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x0C) == 6001, "login Lua item remove should keep first item id");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[2].payload, 0x10) == 0, "login Lua item remove should keep first slot");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::InventorySetEnd), "login Lua item remove should end package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::InventoryEndChange), "login Lua item remove should end inventory change");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua item remove should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items.size() == 2), "login Lua item remove should preserve package slots");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items[0].quantity == 1), "login Lua item remove should update stack quantity");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == 1, "login Lua item remove should persist one quantity change");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].kind == bahamut::map::ItemChangeKind::UpdateItemQuantity, "login Lua item remove should persist quantity update");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.serverItemId == 5001, "login Lua item remove should persist updated server item id");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.quantity == 1, "login Lua item remove should persist updated quantity");
}

void TestLoginRuntimeRoutesLuaItemPackageAddItemAction()
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithTwoNormalItems());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook    = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.itemData             = bahamut::map::MapLuaItemEntry{};
    luaRuntime.itemData->itemId     = 6003;
    luaRuntime.itemData->maxStack   = 1;
    luaRuntime.itemData->durability = 2400;

    bahamut::map::MapLuaRuntimeAction addItem;
    addItem.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem;
    addItem.itemPackageId = bahamut::map::kCharacterItemPackageNormal;
    addItem.itemId        = 6003;
    addItem.quantity      = 1;
    addItem.quality       = 1;

    luaRuntime.runtimeActions = { addItem };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua item add setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua item add stream should build");

    const auto before = bahamut::map::LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((before.Succeeded() && before.character.has_value()), "item allocation should load its saved namespace floor");
    const std::uint64_t expectedNewServerItemId = before.character->nextGeneratedServerItemIdFloor;

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session         = runtime.Sessions().GetSession(0x100);
    const std::size_t               thirdItemOffset = 2 * bahamut::protocol::map::kInventoryItemRecordSize;
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua item add stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 5, "login Lua item add should send update envelope");

    const bahamut::map::CharacterLoadResult reloaded =
        bahamut::map::LoadCharacterCore(0x100);
    const bahamut::map::CharacterInventoryItem* reloadedItem = nullptr;
    if (reloaded.character.has_value())
    {
        for (const bahamut::map::CharacterItemPackage& itemPackage : reloaded.character->itemPackages)
        {
            const auto item = std::find_if(
                itemPackage.items.begin(),
                itemPackage.items.end(),
                [expectedNewServerItemId](const bahamut::map::CharacterInventoryItem& entry)
                {
                    return entry.serverItemId == expectedNewServerItemId;
                });
            if (item != itemPackage.items.end())
            {
                reloadedItem = &*item;
                break;
            }
        }
    }

    BAHAMUT_REQUIRE((expectedNewServerItemId >> 32) == 0x100, "item allocation should stay within the character namespace");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "login Lua item add should begin inventory change");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "login Lua item add should begin package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX08), "login Lua item add should list updated package");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[2].payload, thirdItemOffset) == expectedNewServerItemId, "login Lua item add should allocate runtime server item id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, thirdItemOffset + 0x08) == 1, "login Lua item add should write added quantity");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, thirdItemOffset + 0x0C) == 6003, "login Lua item add should write added item id");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[2].payload, thirdItemOffset + 0x10) == 2, "login Lua item add should write added slot");
    BAHAMUT_REQUIRE(result.clientSends[2].payload[thirdItemOffset + 0x29] == 1, "login Lua item add should mark modifiers present");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, thirdItemOffset + 0x2A) == 2400, "login Lua item add should send full durability");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::InventorySetEnd), "login Lua item add should end package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::InventoryEndChange), "login Lua item add should end inventory change");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua item add should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items.size() == 3), "login Lua item add should append package item");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items[2].serverItemId == expectedNewServerItemId), "login Lua item add should retain runtime server item id");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items[2].itemId == 6003), "login Lua item add should retain added item id");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items[2].modifiers.has_value() && session->character->itemPackages[0].items[2].modifiers->durability == 2400), "login Lua item add should retain full durability");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == 1, "login Lua item add should persist one added item");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].kind == bahamut::map::ItemChangeKind::AddItem, "login Lua item add should persist add operation");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].packageId == bahamut::map::kCharacterItemPackageNormal, "login Lua item add should persist target package");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].slot == 2, "login Lua item add should persist target slot");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.serverItemId == expectedNewServerItemId, "login Lua item add should persist runtime server item id");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.itemId == 6003, "login Lua item add should persist added item id");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.quantity == 1, "login Lua item add should persist added quantity");
    BAHAMUT_REQUIRE((SavedItemChangeCalls(characterInterface.db)[0].item.modifiers.has_value() && SavedItemChangeCalls(characterInterface.db)[0].item.modifiers->durability == 2400), "login Lua item add should persist full durability");
    BAHAMUT_REQUIRE((reloaded.Succeeded() && reloadedItem != nullptr && reloadedItem->modifiers.has_value() && reloadedItem->modifiers->durability == 2400), "login Lua item add should reload persisted durability");
}

TEST_CASE("Login runtime routes Lua item package add item action", "[map][map-runtime-inventory]")
{
    TestLoginRuntimeRoutesLuaItemPackageAddItemAction();
}

static const bahamut::map::CharacterItemPackage* FindNormalPackage(
    const bahamut::map::MapSession* session)
{
    if (session == nullptr || !session->character.has_value())
    {
        return nullptr;
    }

    for (const bahamut::map::CharacterItemPackage& itemPackage :
         session->character->itemPackages)
    {
        if (itemPackage.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            return &itemPackage;
        }
    }

    return nullptr;
}

static bool PackageHasItemId(
    const bahamut::map::CharacterItemPackage& itemPackage,
    std::uint32_t                             itemId)
{
    for (const bahamut::map::CharacterInventoryItem& item : itemPackage.items)
    {
        if (item.itemId == itemId)
        {
            return true;
        }
    }

    return false;
}

TEST_CASE("Login runtime atomic add items batch that cannot fit reports an error and leaves the package unchanged", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacter();
    for (bahamut::map::CharacterItemPackage& itemPackage : character.itemPackages)
    {
        if (itemPackage.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            itemPackage.items.clear();
            for (std::uint32_t index = 0; index < 199; ++index)
            {
                bahamut::map::CharacterInventoryItem item;
                item.serverItemId = 5000 + index;
                item.itemId       = 6000 + index;
                item.quantity     = 1;
                item.quality      = 1;
                itemPackage.items.push_back(item);
            }
        }
    }

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addItems;
    addItems.kind             = bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItems;
    addItems.itemPackageId    = bahamut::map::kCharacterItemPackageNormal;
    addItems.batchItemIds     = { 7001, 7002 };
    addItems.batchQuantities  = { 1, 1 };
    addItems.batchQualities   = { 1, 1 };
    luaRuntime.runtimeActions = { addItems };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "atomic add batch drop setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "atomic add batch drop stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::CharacterItemPackage* normalPackage =
        FindNormalPackage(runtime.Sessions().GetSession(0x100));

    BAHAMUT_REQUIRE(!result.Succeeded(), "atomic add batch that cannot fit should report an error");
    BAHAMUT_REQUIRE((normalPackage != nullptr && normalPackage->items.size() == 199), "atomic add batch that cannot fit should leave the package unchanged");
    BAHAMUT_REQUIRE((normalPackage != nullptr && !PackageHasItemId(*normalPackage, 7001) && !PackageHasItemId(*normalPackage, 7002)), "atomic add batch that cannot fit should add none of the batch items");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).empty(), "atomic add batch that cannot fit should persist no operations");
}

TEST_CASE("Login runtime atomic add items batch applies when all items fit", "[map][map-runtime-inventory]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithItemPackage());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.itemDataEntries   = {
        bahamut::map::MapLuaItemEntry{ .itemId = 7001, .maxStack = 1, .durability = 2400 },
        bahamut::map::MapLuaItemEntry{ .itemId = 7002, .maxStack = 1, .durability = 3600 }
    };

    bahamut::map::MapLuaRuntimeAction addItems;
    addItems.kind             = bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItems;
    addItems.itemPackageId    = bahamut::map::kCharacterItemPackageNormal;
    addItems.batchItemIds     = { 7001, 7002 };
    addItems.batchQuantities  = { 1, 1 };
    addItems.batchQualities   = { 1, 1 };
    luaRuntime.runtimeActions = { addItems };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "atomic add batch fit setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "atomic add batch fit stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::CharacterItemPackage* normalPackage =
        FindNormalPackage(runtime.Sessions().GetSession(0x100));
    const std::vector<SavedItemChangeCall> saved =
        SavedItemChangeCalls(characterInterface.db);

    BAHAMUT_REQUIRE(result.Succeeded(), "atomic add batch that fits should process");
    BAHAMUT_REQUIRE((normalPackage != nullptr && normalPackage->items.size() == 3), "atomic add batch that fits should append every batch item");
    BAHAMUT_REQUIRE((normalPackage != nullptr && PackageHasItemId(*normalPackage, 7001) && PackageHasItemId(*normalPackage, 7002)), "atomic add batch that fits should add both batch items");
    BAHAMUT_REQUIRE(saved.size() == 2, "atomic add batch that fits should persist both adds");
    BAHAMUT_REQUIRE((saved[0].item.modifiers.has_value() && saved[0].item.modifiers->durability == 2400 && saved[1].item.modifiers.has_value() && saved[1].item.modifiers->durability == 3600), "atomic add batch should persist full condition for every item");
}

TEST_CASE("Login runtime routes Lua equipment set action", "[map][map-runtime-inventory]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithTwoNormalItems());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnBeginLogin;

    bahamut::map::MapLuaItemEntry weapon;
    weapon.itemId             = 6001;
    weapon.equipPoint         = 39;
    weapon.isEquipment        = true;
    weapon.compatibility      = 1004;
    weapon.graphicWeaponId    = 76;
    weapon.graphicEquipmentId = 1;
    weapon.graphicVariantId   = 10;
    bahamut::map::MapLuaItemEntry body;
    body.itemId                = 6002;
    body.equipPoint            = 10;
    body.isEquipment           = true;
    body.compatibility         = 1004;
    body.graphicEquipmentId    = 2;
    body.graphicVariantId      = 3;
    luaRuntime.itemDataEntries = { weapon, body };

    bahamut::map::MapLuaRuntimeAction equipmentSet;
    equipmentSet.kind                 = bahamut::map::MapLuaRuntimeActionKind::EquipmentSet;
    equipmentSet.sourceItemPackageId  = bahamut::map::kCharacterItemPackageNormal;
    equipmentSet.equipmentSlots       = { 0, 9 };
    equipmentSet.equipmentSourceSlots = { 0, 1 };
    luaRuntime.runtimeActions         = { equipmentSet };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua equipment set setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua equipment set stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua equipment set stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua equipment set should keep loaded character");
    BAHAMUT_REQUIRE(session->character->activeEquipment.entries.size() == 2, "login Lua equipment set should update active equipment");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == 2, "login Lua equipment set should persist two equipment rows");

    BAHAMUT_REQUIRE(session->character->activeEquipment.entries[0].equipSlot == 0, "login Lua equipment set should keep first equip slot");
    BAHAMUT_REQUIRE(session->character->activeEquipment.entries[0].serverItemId == 5001, "login Lua equipment set should link first server item");
    BAHAMUT_REQUIRE((session->character->activeEquipment.entries[0].normalItemIndex.has_value() && *session->character->activeEquipment.entries[0].normalItemIndex == 0), "login Lua equipment set should link first normal inventory index");
    BAHAMUT_REQUIRE(session->character->activeEquipment.entries[1].equipSlot == 9, "login Lua equipment set should keep common equip slot");
    BAHAMUT_REQUIRE(session->character->activeEquipment.entries[1].serverItemId == 5002, "login Lua equipment set should link common server item");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].kind == bahamut::map::ItemChangeKind::EquipItem, "login Lua equipment set should persist equip operation");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].packageId == 22, "login Lua equipment set should use active class for class slot");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].slot == 0, "login Lua equipment set should persist class equip slot");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.serverItemId == 5001, "login Lua equipment set should persist class server item");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].kind == bahamut::map::ItemChangeKind::EquipItem, "login Lua equipment set should persist common equip operation");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].packageId == 0, "login Lua equipment set should use common class id for underwear");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].slot == 9, "login Lua equipment set should persist common equip slot");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].item.serverItemId == 5002, "login Lua equipment set should persist common server item");
    BAHAMUT_REQUIRE(session->character->appearance.GetId(bahamut::map::CharacterAppearanceSlot::MainHand) == bahamut::map::PackItemGraphic(76, 1, 10, 0), "onBeginLogin equipment set should update the zone-in weapon graphic");
    BAHAMUT_REQUIRE(session->character->appearance.GetId(bahamut::map::CharacterAppearanceSlot::BodyGear) == bahamut::map::PackItemGraphic(0, 2, 3, 0), "onBeginLogin equipment set should update the zone-in body graphic");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterEquipmentAppearanceSql).size() == 2, "onBeginLogin equipment set should persist its appearance after session reconciliation");
}

TEST_CASE("Session begin clears the persisted wrist appearance", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacterWithTwoNormalItems();
    character.appearance.appearanceIds[static_cast<std::size_t>(
        bahamut::map::CharacterAppearanceSlot::LeftWrist)] =
        bahamut::map::PackItemGraphic(98, 1, 1, 0);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const bahamut::map::MapSession*         session   = runtime.Sessions().GetSession(0x100);
    std::unique_ptr<bahamut::db::ResultSet> persisted = bahamut::db::PreparedStmt(
        "SELECT left_index, right_index FROM chara_appearance WHERE character_id = ?",
        std::uint32_t{ 0x100 });
    const std::vector<bahamut::tests::harness::CharacterInterfaceDatabase::RecordedCall>
        appearanceWrites = characterInterface.db.callsMatching(
            bahamut::map::kSaveCharacterEquipmentAppearanceSql);

    BAHAMUT_REQUIRE(result.Succeeded(), "session begin should reconcile a stale wrist appearance");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->appearance.GetId(bahamut::map::CharacterAppearanceSlot::LeftWrist) == 0), "session begin should clear the stale live wrist graphic");
    BAHAMUT_REQUIRE(appearanceWrites.size() == 1, "stale wrist reconciliation should persist one appearance update");
    BAHAMUT_REQUIRE((persisted != nullptr && persisted->Next()), "stale wrist reconciliation should preserve the appearance row");
    BAHAMUT_REQUIRE((persisted->Get<std::uint32_t>("left_index") == 0 && persisted->Get<std::uint32_t>("right_index") == 0), "stale wrist reconciliation should clear both persisted wrist graphics");
}

TEST_CASE("Login runtime changes class from equipped weapon", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore          character = MakeCharacterWithTwoNormalItems();
    bahamut::map::CharacterInventoryItem oldWeapon;
    oldWeapon.serverItemId = 5003;
    oldWeapon.itemId       = 6003;
    oldWeapon.quantity     = 1;
    oldWeapon.quality      = 1;
    character.itemPackages[0].items.push_back(oldWeapon);
    bahamut::map::CharacterInventoryItem commonUnderwear;
    commonUnderwear.serverItemId = 5004;
    commonUnderwear.itemId       = 6004;
    commonUnderwear.quantity     = 1;
    commonUnderwear.quality      = 1;
    character.itemPackages[0].items.push_back(commonUnderwear);
    character.classLevels.gla         = 12;
    character.hotbar.classId          = bahamut::ClassId::Thm;
    character.hotbar.entries          = { { 2, 27150, 111, 5 } };
    character.activeEquipment.classId = bahamut::ClassId::Thm;
    character.activeEquipment.entries = {
        { 0, 5003, 6003, std::size_t{ 2 } },
        { 9, 5004, 6004, std::size_t{ 3 } }
    };
    character.appearance.appearanceIds[static_cast<std::size_t>(
        bahamut::map::CharacterAppearanceSlot::MainHand)] =
        bahamut::map::PackItemGraphic(99, 1, 1, 0);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(std::move(character));
    characterInterface.db.onSelect(
        std::string(bahamut::map::kGetCharacterAttributeAllocationSql),
        { "strength_spent", "vitality_spent", "dexterity_spent", "intelligence_spent", "mind_spent", "piety_spent" },
        {});
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.itemData          = bahamut::map::MapLuaItemEntry{
        6001, "Test Sword", "Sword", 1, 0, false, false, 10, 2500, 3
    };
    luaRuntime.itemData->isEquipment        = true;
    luaRuntime.itemData->compatibility      = 1004;
    luaRuntime.itemData->graphicWeaponId    = 76;
    luaRuntime.itemData->graphicEquipmentId = 1;
    luaRuntime.itemData->graphicVariantId   = 10;
    luaRuntime.itemData->equipPoint         = 39;
    bahamut::map::MapLuaItemEntry undershirt;
    undershirt.itemId             = 6004;
    undershirt.isEquipment        = true;
    undershirt.compatibility      = 1004;
    undershirt.graphicEquipmentId = 2;
    undershirt.equipPoint         = 10;
    luaRuntime.itemDataEntries.push_back(undershirt);
    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 0;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = bahamut::map::kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "weapon class-change stream should build");

    bahamut::map::MapRuntimeResult sessionBegin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    const bahamut::map::MapSession* loadedSession = runtime.Sessions().GetSession(0x100);
    const bool                      loginAppearanceCleared =
        loadedSession != nullptr && loadedSession->character.has_value() &&
        loadedSession->character->appearance.GetId(
            bahamut::map::CharacterAppearanceSlot::MainHand) == 0;
    characterInterface.db.onSelect(
        std::string(bahamut::map::kGetCharacterHotbarSql),
        { "hotbar_slot", "command_id", "recast_time" },
        { { static_cast<std::int64_t>(4),
            static_cast<std::int64_t>(26001),
            static_cast<std::int64_t>(222) } });
    characterInterface.db.onSelect(
        std::string(bahamut::map::kGetCharacterEquipmentSql),
        { "equip_slot", "item_instance_id" },
        { { static_cast<std::int64_t>(2), static_cast<std::uint64_t>(5002) },
          { static_cast<std::int64_t>(9), static_cast<std::uint64_t>(5004) },
          { static_cast<std::int64_t>(13), static_cast<std::uint64_t>(5999) } });
    const bahamut::map::MapRuntimeResult result =
        RunControlThenClientStream(runtime, std::move(sessionBegin), *bytes);
    BAHAMUT_REQUIRE(result.clientSends.size() >= 29, "weapon class change should emit its complete packet stream");
    const bahamut::map::MapSession*        session = runtime.Sessions().GetSession(0x100);
    const std::vector<SavedItemChangeCall> equipmentSaves =
        SavedItemChangeCalls(characterInterface.db);
    const auto& dbCalls    = characterInterface.db.calls();
    const auto  classWrite = std::find_if(
        dbCalls.begin(),
        dbCalls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::map::kSavePlayerClassJobSql;
        });
    const auto equipmentWrite = std::find_if(
        dbCalls.begin(),
        dbCalls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::map::kEquipCharacterInventoryItemSql;
        });
    const auto appearanceWrite = std::find_if(
        dbCalls.begin(),
        dbCalls.end(),
        [](const auto& call)
        {
            return call.query == bahamut::map::kSaveCharacterEquipmentAppearanceSql;
        });
    const std::optional<PropertyView> mainSkill = FindProperty(
        result.clientSends[14],
        "charaWork.parameterSave.state_mainSkill[0]");
    const std::optional<PropertyView> mainSkillLevel = FindProperty(
        result.clientSends[14],
        "charaWork.parameterSave.state_mainSkillLevel");
    const std::optional<PropertyView> restBonus = FindProperty(
        result.clientSends[22],
        "playerWork.restBonusExpRate");
    const std::optional<PropertyView> clearedHotbarSlot = FindProperty(
        result.clientSends[24],
        "charaWork.parameterSave.commandSlot_compatibility[2]");
    const std::optional<PropertyView> targetHotbarSlot = FindProperty(
        result.clientSends[26],
        "charaWork.parameterSave.commandSlot_compatibility[4]");

    const std::array expectedOpcodes = {
        bahamut::protocol::MapServerOpcode::InventoryBeginChange,
        bahamut::protocol::MapServerOpcode::InventorySetBegin,
        bahamut::protocol::MapServerOpcode::InventoryListX08,
        bahamut::protocol::MapServerOpcode::InventorySetBegin,
        bahamut::protocol::MapServerOpcode::LinkedItemListX01,
        bahamut::protocol::MapServerOpcode::LinkedItemListX01,
        bahamut::protocol::MapServerOpcode::LinkedItemListX01,
        bahamut::protocol::MapServerOpcode::InventorySetEnd,
        bahamut::protocol::MapServerOpcode::InventorySetEnd,
        bahamut::protocol::MapServerOpcode::InventoryEndChange,
        bahamut::protocol::MapServerOpcode::SetCurrentJob,
        bahamut::protocol::MapServerOpcode::SetActorAppearance,
        bahamut::protocol::MapServerOpcode::GameMessageWithActor4,
        bahamut::protocol::MapServerOpcode::GameMessageWithActor4,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
    };

    BAHAMUT_REQUIRE(loginAppearanceCleared, "session begin should discard stale persisted equipment appearance");
    BAHAMUT_REQUIRE(result.Succeeded(), "weapon equip should change class");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->parameters.mainSkill == bahamut::ClassId::Gla && session->character->parameters.mainSkillLevel == 12 && session->character->currentJob == bahamut::kNoClassId), "weapon equip should activate the weapon's class");
    BAHAMUT_REQUIRE((session->character->activeEquipment.classId == bahamut::ClassId::Gla && session->character->activeEquipment.entries.size() == 3 && session->character->activeEquipment.entries[0].serverItemId == 5001), "weapon equip should load the target gearset and install the weapon");
    BAHAMUT_REQUIRE((session->character->activeEquipment.entries[1].equipSlot == 2 && session->character->activeEquipment.entries[1].serverItemId == 5002), "weapon equip should retain the target class gearset");
    BAHAMUT_REQUIRE((session->character->activeEquipment.entries[2].equipSlot == 9 && session->character->activeEquipment.entries[2].serverItemId == 5004), "weapon equip should retain common underwear and ignore stale gearset rows");
    BAHAMUT_REQUIRE(HasExactOpcodes(result, expectedOpcodes), "weapon class change should preserve the complete client packet order");
    BAHAMUT_REQUIRE((FindProperty(result.clientSends[result.clientSends.size() - 2], "charaWork.command[12]").has_value() && FindProperty(result.clientSends.back(), "charaWork.parameterTemp.otherClassAbilityCount[1]").has_value()), "class transition should finish with Synthesize visibility and additional capacity");
    BAHAMUT_REQUIRE((ReadUInt64At(result.clientSends[2].payload, 0) == 5001 && ReadUInt64At(result.clientSends[2].payload, bahamut::protocol::map::kInventoryItemRecordSize) == 5003 && ReadUInt32At(result.clientSends[2].payload, 0x380) == 2), "class change should refresh the equipped and displaced weapons");
    BAHAMUT_REQUIRE((ReadUInt16At(result.clientSends[4].payload, 0) == 0 && ReadUInt16At(result.clientSends[5].payload, 0) == 2 && ReadUInt16At(result.clientSends[6].payload, 0) == 9), "class change should link target and common slots in order");
    BAHAMUT_REQUIRE((result.clientSends[10].payload.size() == 0x08 && ReadUInt32At(result.clientSends[10].payload, 0) == 0 && ReadUInt32At(result.clientSends[10].payload, 4) == 0), "class change should preserve the retail current-job payload");
    BAHAMUT_REQUIRE((result.clientSends[12].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset] == 0x00 && ReadBigEndianUInt32At(result.clientSends[12].payload, bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 1) == 0 && result.clientSends[12].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 5] == 0x00 && ReadBigEndianUInt32At(result.clientSends[12].payload, bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 6) == 0 && result.clientSends[12].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 10] == 0x06 && ReadBigEndianUInt32At(result.clientSends[12].payload, bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 11) == 0x100 && result.clientSends[12].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 15] == 0x00 && ReadBigEndianUInt32At(result.clientSends[12].payload, bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 16) == 3 && result.clientSends[12].payload[bahamut::protocol::map::kGameMessageWithActorLuaParamsOffset + 20] == 0x0F), "class change message should preserve the retail parameter shape");
    BAHAMUT_REQUIRE((mainSkill.has_value() && mainSkillLevel.has_value() && !FindProperty(result.clientSends[14], "charaWork.parameterSave.state_mainSkill[2]").has_value() && ReadUInt8At(result.clientSends[14].payload, mainSkill->valueOffset) == 3 && ReadUInt16At(result.clientSends[14].payload, mainSkillLevel->valueOffset) == 12 && PayloadMatchesString(result.clientSends[14], mainSkillLevel->valueOffset + sizeof(std::uint16_t) + 1, "charaWork/stateForAll")), "class change should preserve the retail class HUD property group");
    const std::optional<PropertyView> potencial = FindProperty(result.clientSends[15], "charaWork.battleSave.potencial");
    BAHAMUT_REQUIRE((potencial.has_value() && ReadUInt32At(result.clientSends[15].payload, potencial->valueOffset) == std::bit_cast<std::uint32_t>(3.75F) && PayloadMatchesString(result.clientSends[15], potencial->valueOffset + sizeof(float) + 1, "charaWork/potencial")), "class change should resend the new level's potencial under charaWork/potencial");
    BAHAMUT_REQUIRE(FindProperty(result.clientSends[20], "charaWork.battleTemp.generalParameter[29]").has_value(), "class change should refresh crafting and gathering stats after the derived attributes");
    BAHAMUT_REQUIRE((restBonus.has_value() && PayloadMatchesString(result.clientSends[22], restBonus->valueOffset + sizeof(float) + 1, "playerWork/expBonus")), "class change should use the retail rest-bonus target");
    BAHAMUT_REQUIRE((clearedHotbarSlot.has_value() && ReadUInt8At(result.clientSends[24].payload, clearedHotbarSlot->valueOffset) == 0 && targetHotbarSlot.has_value() && ReadUInt8At(result.clientSends[26].payload, targetHotbarSlot->valueOffset) == 1), "class change should clear the previous hotbar and set the target hotbar");
    BAHAMUT_REQUIRE(session->character->appearance.GetId(bahamut::map::CharacterAppearanceSlot::MainHand) == bahamut::map::PackItemGraphic(76, 1, 10, 0), "weapon equip should update the visible main hand");
    BAHAMUT_REQUIRE((session->character->hotbar.classId == bahamut::ClassId::Gla && session->character->hotbar.entries.size() == 1 && session->character->hotbar.entries[0].hotbarSlot == 4 && session->character->hotbar.entries[0].commandId == 26001), "weapon equip should load the target class hotbar");
    BAHAMUT_REQUIRE((classWrite != dbCalls.end() && classWrite->params.size() == 3 && bahamut::db::testing::ParamAs<std::uint16_t>(classWrite->params[0]) == 3 && bahamut::db::testing::ParamAs<std::uint8_t>(classWrite->params[1]) == 0), "weapon equip should persist the target class");
    BAHAMUT_REQUIRE((equipmentSaves.size() == 1 && equipmentSaves[0].packageId == 3 && equipmentSaves[0].slot == 0 && equipmentSaves[0].item.serverItemId == 5001), "weapon equip should persist the weapon under the target class");
    BAHAMUT_REQUIRE((classWrite != dbCalls.end() && equipmentWrite != dbCalls.end() && appearanceWrite != dbCalls.end() && std::distance(dbCalls.begin(), classWrite) >= 2 && std::prev(classWrite)->query == bahamut::map::kLockCharacterRowSql && std::prev(classWrite, 2)->query == "START TRANSACTION" && std::next(classWrite) == equipmentWrite && std::next(equipmentWrite) != dbCalls.end() && std::next(equipmentWrite) == appearanceWrite && std::next(appearanceWrite) != dbCalls.end() && std::next(appearanceWrite)->query == "COMMIT"), "class, weapon, and appearance writes should share one transaction");
}

TEST_CASE("mainhand class changes publish unchanged additional action compatibility", "[map][class-actions][inventory][map-runtime-inventory]")
{
    using namespace bahamut::map;
    constexpr std::uint32_t commandId   = 27228U;
    constexpr std::uint16_t slot        = 8U;
    constexpr std::uint32_t recast      = 4000000000U;
    auto                    character   = MakeCharacterWithItemPackage();
    character.parameters.mainSkill      = bahamut::ClassId::Gla;
    character.parameters.mainSkillLevel = character.classLevels.gla = 30;
    character.classLevels.arc                                       = 1;
    character.playTime                                              = 1;
    character.hotbar.classId                                        = bahamut::ClassId::Gla;
    character.hotbar.entries                                        = { { slot, commandId, recast, 10 } };
    character.activeEquipment.classId                               = bahamut::ClassId::Gla;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
    REQUIRE(EquipCommand(character.id, bahamut::ClassId::Thm, slot, commandId, recast).Succeeded());
    const auto hotbarWrites = dbInterface.db.callsMatching(kEquipCharacterHotbarSql).size();

    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.runtimeActionHook = MapLuaHookKind::OnLogin;
    MapLuaItemEntry weapon;
    weapon.itemId             = 6001;
    weapon.name               = "Test Staff";
    weapon.category           = "Staff";
    weapon.maxStack           = 1;
    weapon.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Thm);
    weapon.weaponDamagePower  = 10;
    weapon.damageIntervalMs   = 2500;
    weapon.isEquipment        = true;
    weapon.equipmentLevel     = 1;
    weapon.levelType          = 1;
    weapon.compatibility      = 1004;
    weapon.equipTribe         = 29;
    weapon.graphicWeaponId    = 76;
    weapon.graphicEquipmentId = 1;
    weapon.graphicVariantId   = 10;
    weapon.equipPoint         = 39;
    lua.itemData              = weapon;
    MapLuaRuntimeAction equip;
    equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 0;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    lua.runtimeActions        = { equip };

    SeededMapRuntime runtime(zones, lua);
    runtime.Commands().Register(commandId, { 10 });
    runtime.Commands().availabilityIndex.Add(bahamut::ClassId::Arc, 1, commandId, 1);
    auto control = runtime.ProcessSessionBegin({ character.id, true });
    REQUIRE(control.Succeeded());
    const auto* before = runtime.Sessions().GetSession(character.id);
    REQUIRE(before != nullptr);
    REQUIRE(before->character.has_value());
    CHECK(PrepareAdditionalActionLayout(*before->character, runtime.Commands()).compatibility[slot] == 1);
    const auto login = BuildLanguageCodePacket(character.id, 1);
    REQUIRE(login.has_value());
    const auto bytes = MakeStream({ *login });
    REQUIRE(bytes.has_value());
    const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
    REQUIRE(result.Succeeded());
    const auto* session = runtime.Sessions().GetSession(character.id);
    REQUIRE(session != nullptr);
    REQUIRE(session->character.has_value());
    const auto& after = *session->character;
    CHECK(after.parameters.mainSkill == bahamut::ClassId::Thm);
    CHECK(after.hotbar.classId == bahamut::ClassId::Thm);
    REQUIRE(after.hotbar.entries.size() == 1);
    CHECK(after.hotbar.entries[0].hotbarSlot == slot);
    CHECK(after.hotbar.entries[0].commandId == commandId);
    CHECK(after.hotbar.entries[0].recastTime == recast);
    CHECK(after.hotbar.entries[0].maxRecastSeconds == 10);
    CHECK(PrepareAdditionalActionLayout(after, runtime.Commands()).compatibility[slot] == 0);
    const auto compatibility = std::ranges::find_if(result.clientSends, [](const auto& packet)
                                                    {
                                                        return FindProperty(packet, "charaWork.parameterSave.commandSlot_compatibility[8]").has_value();
                                                    });
    REQUIRE(compatibility != result.clientSends.end());
    const auto property = FindProperty(*compatibility, "charaWork.parameterSave.commandSlot_compatibility[8]");
    CHECK(ReadUInt8At(compatibility->payload, property->valueOffset) == 0);
    CHECK(dbInterface.db.callsMatching(kEquipCharacterHotbarSql).size() == hotbarWrites);
    CHECK(dbInterface.db.callsMatching(kUnequipCharacterHotbarSql).empty());
    for (const auto classId : { bahamut::ClassId::Gla, bahamut::ClassId::Thm })
    {
        const auto saved = bahamut::db::PreparedStmt(std::string(kGetCharacterHotbarSql), character.id, bahamut::ClassIdValue<std::uint8_t>(classId));
        REQUIRE(saved != nullptr);
        REQUIRE(saved->Next());
        CHECK(saved->Get<std::uint16_t>("hotbar_slot") == slot);
        CHECK(saved->Get<std::uint32_t>("command_id") == commandId);
        CHECK(saved->Get<std::uint32_t>("recast_time") == recast);
        CHECK_FALSE(saved->Next());
    }
}

TEST_CASE("Login runtime reports class hotbar load failure", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacterWithTwoNormalItems();
    character.classLevels.gla             = 12;
    character.hotbar.classId              = bahamut::ClassId::Thm;
    character.hotbar.entries              = { { 2, 27150, 111, 5 } };
    character.activeEquipment.classId     = bahamut::ClassId::Thm;
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));
    characterInterface.db.onSelect(
        std::string(bahamut::map::kGetCharacterAttributeAllocationSql),
        { "strength_spent",
          "vitality_spent",
          "dexterity_spent",
          "intelligence_spent",
          "mind_spent",
          "piety_spent" },
        {});
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.itemData          = bahamut::map::MapLuaItemEntry{
        6001, "Test Sword", "Sword", 1, 0, false, false, 10, 2500, 3
    };
    luaRuntime.itemData->isEquipment   = true;
    luaRuntime.itemData->compatibility = 1004;
    luaRuntime.itemData->equipPoint    = 39;
    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 0;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = bahamut::map::kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "class hotbar failure stream should build");

    bahamut::map::MapRuntimeResult sessionBegin =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true });
    characterInterface.db.onSelect(
        std::string(bahamut::map::kGetCharacterEquipmentSql),
        { "equip_slot", "item_instance_id" },
        {});
    characterInterface.db.onFailure(std::string(bahamut::map::kGetCharacterHotbarSql), 2013);
    const bahamut::map::MapRuntimeResult result =
        RunControlThenClientStream(runtime, std::move(sessionBegin), *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "class hotbar load failure should stop runtime");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "class hotbar load failure should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "class hotbar load failure should preserve repository failure");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "class hotbar load failure should not send partial class state");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->parameters.mainSkill == bahamut::ClassId::Thm && session->character->hotbar.classId == bahamut::ClassId::Thm), "class hotbar load failure should preserve live class state");
}

TEST_CASE("Login runtime rejects a main hand weapon in the off hand", "[map][map-runtime-inventory]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        MakeCharacterWithTwoNormalItems());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.itemData          = bahamut::map::MapLuaItemEntry{
        6001, "Test Sword", "Sword", 1, 0, false, false, 10, 2500, 3
    };
    luaRuntime.itemData->isEquipment   = true;
    luaRuntime.itemData->compatibility = 1004;
    luaRuntime.itemData->equipPoint    = 36;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 1;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = bahamut::map::kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "offhand validation stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "main-hand weapon should be rejected in offhand");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "rejected offhand weapon should send no operation");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).empty(), "rejected offhand weapon should not persist");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && std::ranges::none_of(session->character->activeEquipment.entries, [](const bahamut::map::CharacterEquipmentEntry& entry)
                                                                                                  {
                                                                                                      return entry.equipSlot == 1;
                                                                                                  })),
                    "rejected offhand weapon should not enter live equipment");
}

TEST_CASE("Login runtime equips visible equipment without changing class", "[map][map-runtime-inventory]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        MakeCharacterWithTwoNormalItems());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    luaRuntime.itemData          = bahamut::map::MapLuaItemEntry{
        6001, "Test Gloves", "Gloves", 1, 0, false, false, 10, 2500, 22
    };
    luaRuntime.itemData->isEquipment        = true;
    luaRuntime.itemData->compatibility      = 1004;
    luaRuntime.itemData->graphicWeaponId    = 80;
    luaRuntime.itemData->graphicEquipmentId = 1;
    luaRuntime.itemData->equipPoint         = 14;

    bahamut::map::MapLuaRuntimeAction equip;
    equip.kind                = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeEquipment;
    equip.inventorySlot       = 13;
    equip.hasSourceItem       = true;
    equip.sourceItemPackageId = bahamut::map::kCharacterItemPackageNormal;
    equip.sourceItemSlot      = 0;
    luaRuntime.runtimeActions = { equip };

    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "same-class equipment stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const std::array expectedOpcodes = {
        bahamut::protocol::MapServerOpcode::GameMessageWithActor4,
        bahamut::protocol::MapServerOpcode::InventoryBeginChange,
        bahamut::protocol::MapServerOpcode::InventorySetBegin,
        bahamut::protocol::MapServerOpcode::InventoryListX01,
        bahamut::protocol::MapServerOpcode::InventorySetBegin,
        bahamut::protocol::MapServerOpcode::LinkedItemListX01,
        bahamut::protocol::MapServerOpcode::InventorySetEnd,
        bahamut::protocol::MapServerOpcode::InventorySetEnd,
        bahamut::protocol::MapServerOpcode::InventoryEndChange,
        bahamut::protocol::MapServerOpcode::SetActorAppearance,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
    };

    BAHAMUT_REQUIRE(result.Succeeded(), "same-class equipment should equip");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[2].payload, 6) == bahamut::map::kCharacterItemPackageNormal, "same-class equipment should update the normal package first");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[4].payload, 6) == bahamut::map::kCharacterItemPackageEquipment, "same-class equipment should update the equipment package second");
    BAHAMUT_REQUIRE(HasExactOpcodes(result, expectedOpcodes), "same-class equipment should preserve its client packet order");
}

TEST_CASE("Login runtime unequips visible equipment", "[map][map-runtime-inventory]")
{
    bahamut::map::CharacterCore character = MakeCharacterWithTwoNormalItems();
    character.activeEquipment.entries.push_back(
        { 13, 5001, 6001, std::size_t{ 0 } });
    character.appearance.appearanceIds[static_cast<std::size_t>(
        bahamut::map::CharacterAppearanceSlot::HandsGear)] =
        bahamut::map::PackItemGraphic(80, 1, 0, 0);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(
        std::move(character));

    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction unequip;
    unequip.kind              = bahamut::map::MapLuaRuntimeActionKind::PlayerChangeEquipment;
    unequip.inventorySlot     = 13;
    luaRuntime.runtimeActions = { unequip };

    bahamut::map::SeededMapRuntime                    runtime(zoneRegistry, luaRuntime);
    const std::optional<bahamut::protocol::SubPacket> login =
        BuildLanguageCodePacket(0x100, 1);
    const std::optional<std::vector<std::uint8_t>> bytes =
        login.has_value() ? MakeStream({ *login }) : std::nullopt;
    BAHAMUT_REQUIRE(bytes.has_value(), "equipment unequip stream should build");

    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    const bool                      handsRemoved =
        session != nullptr && session->character.has_value() &&
        std::none_of(
            session->character->activeEquipment.entries.begin(),
            session->character->activeEquipment.entries.end(),
            [](const bahamut::map::CharacterEquipmentEntry& entry)
            {
                return entry.equipSlot == 13;
            });
    const std::array expectedOpcodes = {
        bahamut::protocol::MapServerOpcode::GameMessageWithActor4,
        bahamut::protocol::MapServerOpcode::InventoryBeginChange,
        bahamut::protocol::MapServerOpcode::InventorySetBegin,
        bahamut::protocol::MapServerOpcode::InventoryListX01,
        bahamut::protocol::MapServerOpcode::InventorySetBegin,
        bahamut::protocol::MapServerOpcode::InventoryRemoveX01,
        bahamut::protocol::MapServerOpcode::InventorySetEnd,
        bahamut::protocol::MapServerOpcode::InventorySetEnd,
        bahamut::protocol::MapServerOpcode::InventoryEndChange,
        bahamut::protocol::MapServerOpcode::SetActorAppearance,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
        bahamut::protocol::MapServerOpcode::SetActorProperty,
    };

    BAHAMUT_REQUIRE(result.Succeeded(), "visible equipment should unequip");
    BAHAMUT_REQUIRE(handsRemoved, "unequip should remove the active equipment entry");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[2].payload, 6) == bahamut::map::kCharacterItemPackageNormal, "unequip should update the normal package first");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[4].payload, 6) == bahamut::map::kCharacterItemPackageEquipment, "unequip should update the equipment package second");
    BAHAMUT_REQUIRE(session->character->appearance.GetId(bahamut::map::CharacterAppearanceSlot::HandsGear) == bahamut::map::PackItemGraphic(0, 1, 0, 0), "unequip should restore the bare-hands graphic");
    BAHAMUT_REQUIRE(HasExactOpcodes(result, expectedOpcodes), "unequip should preserve its client packet order");
}

static void CheckZoneInContextualCommands(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    primaryCommand,
    std::uint32_t                                    secondaryCommand)
{
    const std::array<std::pair<std::string_view, std::uint32_t>, 4> expected = {
        std::pair{ "charaWork.command[20]", primaryCommand },
        std::pair{ "charaWork.command[21]", secondaryCommand },
        std::pair{ "charaWork.commandCategory[20]", primaryCommand != 0 ? 6U : 0U },
        std::pair{ "charaWork.commandCategory[21]", secondaryCommand != 0 ? 6U : 0U }
    };
    for (std::size_t index = 0; index < expected.size(); ++index)
    {
        const auto& [name, value] = expected[index];
        std::size_t occurrences   = 0;
        for (const auto& packet : packets)
        {
            if (!HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty))
            {
                continue;
            }
            const auto property = FindProperty(packet, name);
            if (!property.has_value())
            {
                continue;
            }
            ++occurrences;
            const bool category = index >= 2;
            CHECK(property->size == (category ? sizeof(std::uint8_t) : sizeof(std::uint32_t)));
            CHECK((category ? ReadUInt8At(packet.payload, property->valueOffset)
                            : ReadUInt32At(packet.payload, property->valueOffset)) == value);
        }
        CHECK(occurrences == 1);
    }
}

static const bahamut::protocol::SubPacket& CheckContextualCommandPacket(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    primaryCommand,
    std::uint32_t                                    secondaryCommand)
{
    const auto hasContextualCommands = [](const bahamut::protocol::SubPacket& packet)
    {
        return HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorProperty) &&
               FindProperty(packet, "charaWork.command[20]").has_value();
    };
    REQUIRE(std::count_if(packets.begin(), packets.end(), hasContextualCommands) == 1);
    const auto packet = std::find_if(packets.begin(), packets.end(), hasContextualCommands);
    REQUIRE(packet != packets.end());
    const auto primary           = FindProperty(*packet, "charaWork.command[20]");
    const auto secondary         = FindProperty(*packet, "charaWork.command[21]");
    const auto primaryCategory   = FindProperty(*packet, "charaWork.commandCategory[20]");
    const auto secondaryCategory = FindProperty(*packet, "charaWork.commandCategory[21]");
    REQUIRE(primary.has_value());
    REQUIRE(secondary.has_value());
    REQUIRE(primaryCategory.has_value());
    REQUIRE(secondaryCategory.has_value());
    CHECK(primary->size == sizeof(std::uint32_t));
    CHECK(secondary->size == sizeof(std::uint32_t));
    CHECK(primaryCategory->size == sizeof(std::uint8_t));
    CHECK(secondaryCategory->size == sizeof(std::uint8_t));
    CHECK(ReadUInt32At(packet->payload, primary->valueOffset) == primaryCommand);
    CHECK(ReadUInt32At(packet->payload, secondary->valueOffset) == secondaryCommand);
    CHECK(ReadUInt8At(packet->payload, primaryCategory->valueOffset) == (primaryCommand != 0 ? 6 : 0));
    CHECK(ReadUInt8At(packet->payload, secondaryCategory->valueOffset) == (secondaryCommand != 0 ? 6 : 0));
    CHECK(primary->valueOffset < secondary->valueOffset);
    CHECK(secondary->valueOffset < primaryCategory->valueOffset);
    CHECK(primaryCategory->valueOffset < secondaryCategory->valueOffset);
    CHECK(PayloadMatchesString(*packet, secondaryCategory->valueOffset + sizeof(std::uint8_t) + 1, "charaWork/command"));
    return *packet;
}

TEST_CASE("gathering class equip publishes contextual commands after saving", "[map][inventory][gathering][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (const auto classId : { bahamut::ClassId::Min, bahamut::ClassId::Btn })
    {
        for (const bool failSave : { false, true })
        {
            CAPTURE(classId, failSave);
            auto character     = MakeCharacterWithItemPackage();
            character.playTime = 1;
            REQUIRE(character.classLevels.SetLevelForClassId(classId, 12));
            character.hotbar.classId          = character.parameters.mainSkill;
            character.activeEquipment.classId = character.parameters.mainSkill;
            bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
            auto                                                      zones = MakeZoneRegistry();
            FakeMapLuaRuntime                                         lua;
            lua.runtimeActionHook = MapLuaHookKind::OnLogin;
            MapLuaItemEntry tool;
            tool.itemId             = 6001;
            tool.category           = "Normal/ToolItem";
            tool.mainSkill          = bahamut::ClassIdValue(classId);
            tool.isEquipment        = true;
            tool.compatibility      = 1004;
            tool.equipPoint         = 39;
            tool.graphicWeaponId    = 76;
            tool.graphicEquipmentId = 1;
            lua.itemData            = tool;
            MapLuaRuntimeAction equip;
            equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
            equip.inventorySlot       = 0;
            equip.hasSourceItem       = true;
            equip.sourceItemPackageId = kCharacterItemPackageNormal;
            equip.sourceItemSlot      = 0;
            lua.runtimeActions        = { equip };
            SeededMapRuntime runtime(zones, lua);
            auto             control = runtime.ProcessSessionBegin({ character.id, true });
            REQUIRE(control.Succeeded());
            const auto* session = runtime.Sessions().GetSession(character.id);
            REQUIRE(session != nullptr);
            REQUIRE(session->character.has_value());
            const auto before           = *session->character;
            const auto classWrites      = dbInterface.db.callsMatching(kSavePlayerClassJobSql).size();
            const auto equipmentWrites  = dbInterface.db.callsMatching(kEquipCharacterInventoryItemSql).size();
            const auto appearanceWrites = dbInterface.db.callsMatching(kSaveCharacterEquipmentAppearanceSql).size();
            const auto rollbacks        = dbInterface.db.callsMatching("ROLLBACK").size();
            if (failSave)
            {
                dbInterface.db.onFailureOnce(std::string(kSaveCharacterEquipmentAppearanceSql), 1);
            }
            const auto login = BuildLanguageCodePacket(character.id, 1);
            REQUIRE(login.has_value());
            const auto bytes = MakeStream({ *login });
            REQUIRE(bytes.has_value());
            const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
            CHECK(result.Succeeded() == !failSave);
            CHECK(dbInterface.db.callsMatching(kSavePlayerClassJobSql).size() == classWrites + 1);
            CHECK(dbInterface.db.callsMatching(kEquipCharacterInventoryItemSql).size() == equipmentWrites + 1);
            CHECK(dbInterface.db.callsMatching(kSaveCharacterEquipmentAppearanceSql).size() == appearanceWrites + 1);
            CHECK(dbInterface.db.callsMatching("ROLLBACK").size() == rollbacks + (failSave ? 1 : 0));
            const auto reloaded = LoadCharacterCore(character.id);
            REQUIRE(reloaded.Succeeded());
            if (failSave)
            {
                CHECK(result.characterRepositoryError == CharacterRepositoryError::QueryFailed);
                CHECK(result.clientSends.empty());
                CheckZoneInContextualCommands(result.zoneInClientSends, 0, 0);
                CHECK(session->character->parameters.mainSkill == before.parameters.mainSkill);
                CHECK(session->character->parameters.mainSkillLevel == before.parameters.mainSkillLevel);
                CHECK(session->character->currentJob == before.currentJob);
                CHECK(session->character->hotbar.classId == before.hotbar.classId);
                CHECK(session->character->activeEquipment.entries.empty());
                CHECK(session->character->appearance.appearanceIds == before.appearance.appearanceIds);
                CHECK(reloaded.character->parameters.mainSkill == before.parameters.mainSkill);
                CHECK(reloaded.character->activeEquipment.entries.empty());
                CHECK(reloaded.character->appearance.appearanceIds == before.appearance.appearanceIds);
            }
            else
            {
                CHECK(session->character->parameters.mainSkill == classId);
                CHECK(session->character->parameters.mainSkillLevel == 12);
                CHECK(session->character->hotbar.classId == classId);
                REQUIRE(session->character->activeEquipment.entries.size() == 1);
                CHECK(session->character->activeEquipment.entries[0].equipSlot == 0);
                CHECK(session->character->activeEquipment.entries[0].serverItemId == 5001);
                CHECK(reloaded.character->parameters.mainSkill == classId);
                REQUIRE(reloaded.character->activeEquipment.entries.size() == 1);
                CHECK(reloaded.character->activeEquipment.entries[0].serverItemId == 5001);
                const auto& packet = CheckContextualCommandPacket(
                    result.clientSends,
                    kCharacterHotbarCommandPrefix | (classId == bahamut::ClassId::Min ? gathering::kCommandMine : gathering::kCommandLog),
                    0);
                const auto synthesize = FindProperty(packet, "charaWork.command[12]");
                REQUIRE(synthesize.has_value());
                CHECK(ReadUInt32At(packet.payload, synthesize->valueOffset) == 0);
            }
        }
    }
}

TEST_CASE("tool class equip replaces the weapon model with the retail tool slots", "[map][inventory][gathering][map-runtime-inventory]")
{
    using namespace bahamut::map;

    // Retail class changes to Weaver (748/1/50) and Botanist (838/1/20) send the
    // tool in MainHand and leave OffHand and both special slots empty.
    struct ToolCase
    {
        std::uint8_t  classId;
        std::uint16_t weaponId;
        std::uint16_t variantId;
    };

    for (const auto row : { ToolCase{ static_cast<std::uint8_t>(bahamut::ClassId::Wvr), 748, 50 }, ToolCase{ static_cast<std::uint8_t>(bahamut::ClassId::Btn), 838, 20 } })
    {
        CAPTURE(row.classId);
        auto character = MakeCharacterWithItemPackage();
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassIdFromValue(row.classId), 12));
        character.hotbar.classId          = character.parameters.mainSkill;
        character.activeEquipment.classId = character.parameters.mainSkill;
        character.appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::MainHand)] =
            PackItemGraphic(76, 1, 10, 0);
        character.appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::OffHand)] =
            PackItemGraphic(58, 1, 0, 0);
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        auto                                                      zones = MakeZoneRegistry();
        FakeMapLuaRuntime                                         lua;
        lua.runtimeActionHook = MapLuaHookKind::OnLogin;
        MapLuaItemEntry tool;
        tool.itemId             = 6001;
        tool.category           = "Normal/ToolItem";
        tool.mainSkill          = row.classId;
        tool.isEquipment        = true;
        tool.compatibility      = 1004;
        tool.equipPoint         = 39;
        tool.graphicWeaponId    = row.weaponId;
        tool.graphicEquipmentId = 1;
        tool.graphicVariantId   = row.variantId;
        lua.itemData            = tool;
        MapLuaRuntimeAction equip;
        equip.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
        equip.inventorySlot       = 0;
        equip.hasSourceItem       = true;
        equip.sourceItemPackageId = kCharacterItemPackageNormal;
        equip.sourceItemSlot      = 0;
        lua.runtimeActions        = { equip };
        SeededMapRuntime runtime(zones, lua);
        auto             control = runtime.ProcessSessionBegin({ character.id, true });
        REQUIRE(control.Succeeded());
        const auto login = BuildLanguageCodePacket(character.id, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
        REQUIRE(result.Succeeded());
        CHECK(ContainsOpcode(result, bahamut::protocol::MapServerOpcode::SetActorAppearance));
        const auto* session = runtime.Sessions().GetSession(character.id);
        REQUIRE((session != nullptr && session->character.has_value()));
        const auto& appearance = session->character->appearance;
        CHECK(session->character->parameters.mainSkill == bahamut::ClassIdFromValue(row.classId));
        CHECK(appearance.GetId(CharacterAppearanceSlot::MainHand) == PackItemGraphic(row.weaponId, 1, row.variantId, 0));
        CHECK(appearance.GetId(CharacterAppearanceSlot::OffHand) == 0U);
        CHECK(appearance.GetId(CharacterAppearanceSlot::SpMainHand) == 0U);
        CHECK(appearance.GetId(CharacterAppearanceSlot::SpOffHand) == 0U);
    }
}

namespace
{

struct SeedGraphic
{
    std::uint32_t weaponId;
    std::uint32_t equipmentId;
    std::uint32_t variantId;
    std::uint32_t colorId;
};

// Reads the shipped item graphic seeds so the tests below use the authored
// tuples rather than copies of them.
std::map<std::uint32_t, SeedGraphic> ReadSeedGraphics(const char* path, const std::regex& pattern)
{
    std::ifstream input(path);
    REQUIRE(input.is_open());
    const std::string                    sql{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    std::map<std::uint32_t, SeedGraphic> rows;
    for (std::sregex_iterator it(sql.begin(), sql.end(), pattern), end; it != end; ++it)
    {
        const auto number = [&it](std::size_t group)
        {
            return static_cast<std::uint32_t>(std::stoul((*it)[group].str()));
        };
        rows[number(1)] = { number(2), number(3), number(4), (*it).size() > 5 ? number(5) : 0U };
    }
    return rows;
}

std::map<std::uint32_t, SeedGraphic> ReadMainSeedGraphics()
{
    return ReadSeedGraphics("sql/item_graphics.sql", std::regex(R"sql(VALUES \((\d+), (\d+), (\d+), (\d+), (\d+), (?:\d+|NULL), (?:\d+|NULL), (?:\d+|NULL)\);)sql"));
}

std::map<std::uint32_t, SeedGraphic> ReadExtraSeedGraphics()
{
    return ReadSeedGraphics("sql/item_graphics.sql", std::regex(R"sql(VALUES \((\d+), \d+, \d+, \d+, \d+, (\d+), (\d+), (\d+)\);)sql"));
}

// The value the last SetActorAppearance packet carried for one slot.
std::optional<std::uint32_t> LastEmittedAppearanceId(
    const bahamut::map::MapRuntimeResult& result,
    bahamut::map::CharacterAppearanceSlot slot)
{
    std::optional<std::uint32_t> value;
    for (const auto& packet : result.clientSends)
    {
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::SetActorAppearance))
        {
            value = ReadUInt32At(packet.payload, 8U + 8U * static_cast<std::size_t>(slot));
        }
    }
    return value;
}

bahamut::map::MapLuaItemEntry PugilistWeaponFromSeed(
    std::uint32_t                               itemId,
    const std::map<std::uint32_t, SeedGraphic>& mainRows,
    const std::map<std::uint32_t, SeedGraphic>& extraRows,
    bool                                        withExtra)
{
    REQUIRE(mainRows.contains(itemId));
    bahamut::map::MapLuaItemEntry weapon;
    weapon.itemId             = itemId;
    weapon.category           = "Normal/StandardItem";
    weapon.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Pug);
    weapon.equipPoint         = 37;
    weapon.equipmentLevel     = 1;
    weapon.levelType          = 0;
    weapon.isEquipment        = true;
    weapon.compatibility      = 2130;
    weapon.equipTribe         = 29;
    weapon.graphicWeaponId    = mainRows.at(itemId).weaponId;
    weapon.graphicEquipmentId = mainRows.at(itemId).equipmentId;
    weapon.graphicVariantId   = mainRows.at(itemId).variantId;
    weapon.graphicColorId     = mainRows.at(itemId).colorId;
    if (withExtra)
    {
        REQUIRE(extraRows.contains(itemId));
        weapon.extraGraphicWeaponId    = extraRows.at(itemId).weaponId;
        weapon.extraGraphicEquipmentId = extraRows.at(itemId).equipmentId;
        weapon.extraGraphicVariantId   = extraRows.at(itemId).variantId;
    }
    return weapon;
}

// The sql/item.sql and sql/equipment.sql row 6071001, Dated Bronze Mortar.
bahamut::map::MapLuaItemEntry AlchemistMortarFromSeed(const std::map<std::uint32_t, SeedGraphic>& mainRows)
{
    REQUIRE(mainRows.contains(6071001U));
    bahamut::map::MapLuaItemEntry mortar;
    mortar.itemId             = 6071001;
    mortar.category           = "Normal/ToolItem";
    mortar.kind               = 6016;
    mortar.mainSkill          = static_cast<std::uint8_t>(bahamut::ClassId::Alc);
    mortar.equipPoint         = 40;
    mortar.equipmentLevel     = 10;
    mortar.levelType          = 0;
    mortar.isEquipment        = true;
    mortar.compatibility      = 2143;
    mortar.equipTribe         = 29;
    mortar.graphicWeaponId    = mainRows.at(6071001U).weaponId;
    mortar.graphicEquipmentId = mainRows.at(6071001U).equipmentId;
    mortar.graphicVariantId   = mainRows.at(6071001U).variantId;
    mortar.graphicColorId     = mainRows.at(6071001U).colorId;
    return mortar;
}

} // namespace

TEST_CASE("Pugilist equip keeps the authored off-hand graphic", "[map][inventory][appearance][map-runtime-inventory]")
{
    using namespace bahamut::map;
    const auto mainRows  = ReadMainSeedGraphics();
    const auto extraRows = ReadExtraSeedGraphics();

    // 4020001 Weathered Hora, 4020010 and 4020112 author an off-hand model equal
    // to the main-hand model; 4020002 authors the next model and is the control.
    struct Row
    {
        std::uint32_t itemId;
        bool          authoredIsNextModel;
    };

    for (const Row row : { Row{ 4020001U, false }, Row{ 4020010U, false }, Row{ 4020112U, false }, Row{ 4020002U, true } })
    {
        CAPTURE(row.itemId);
        REQUIRE(mainRows.contains(row.itemId));
        REQUIRE(extraRows.contains(row.itemId));
        const SeedGraphic& authoredMain  = mainRows.at(row.itemId);
        const SeedGraphic& authoredExtra = extraRows.at(row.itemId);
        REQUIRE((authoredExtra.weaponId == authoredMain.weaponId + 1U) == row.authoredIsNextModel);

        const auto observed = RunEquipmentRequest(PugilistWeaponFromSeed(row.itemId, mainRows, extraRows, true), static_cast<std::uint8_t>(bahamut::ClassId::Pug), 0, 50, 0);
        REQUIRE(observed.result.Succeeded());
        REQUIRE(observed.character.has_value());
        REQUIRE(observed.saved.has_value());
        const std::uint32_t mainGraphic = PackItemGraphic(authoredMain.weaponId, authoredMain.equipmentId, authoredMain.variantId, authoredMain.colorId);
        const std::uint32_t offGraphic  = PackItemGraphic(authoredExtra.weaponId, authoredExtra.equipmentId, authoredExtra.variantId, 0);
        CHECK(observed.character->appearance.GetId(CharacterAppearanceSlot::MainHand) == mainGraphic);
        CHECK(observed.character->appearance.GetId(CharacterAppearanceSlot::OffHand) == offGraphic);
        CHECK(LastEmittedAppearanceId(observed.result, CharacterAppearanceSlot::MainHand) == mainGraphic);
        CHECK(LastEmittedAppearanceId(observed.result, CharacterAppearanceSlot::OffHand) == offGraphic);
        CHECK(observed.saved->appearance.GetId(CharacterAppearanceSlot::MainHand) == mainGraphic);
        CHECK(observed.saved->appearance.GetId(CharacterAppearanceSlot::OffHand) == offGraphic);
    }

    // Without an authored extra graphic the right/left fist pair is kept.
    const SeedGraphic&  horaMain   = mainRows.at(4020001U);
    const std::uint32_t pairedFist = PackItemGraphic(horaMain.weaponId + 1U, horaMain.equipmentId, horaMain.variantId, 0);
    const auto          fallback   = RunEquipmentRequest(PugilistWeaponFromSeed(4020001U, mainRows, extraRows, false), static_cast<std::uint8_t>(bahamut::ClassId::Pug), 0, 50, 0);
    REQUIRE(fallback.result.Succeeded());
    REQUIRE(fallback.character.has_value());
    CHECK(fallback.character->appearance.GetId(CharacterAppearanceSlot::OffHand) == pairedFist);
    CHECK(LastEmittedAppearanceId(fallback.result, CharacterAppearanceSlot::OffHand) == pairedFist);
}

TEST_CASE("Alchemist off-hand equip projects the special off-hand graphic", "[map][inventory][appearance][map-runtime-inventory]")
{
    using namespace bahamut::map;
    const auto            mainRows = ReadMainSeedGraphics();
    const SeedGraphic&    authored = mainRows.at(6071001U);
    const std::uint32_t   normal   = PackItemGraphic(authored.weaponId, authored.equipmentId, authored.variantId, authored.colorId);
    const std::uint32_t   special  = PackItemGraphic(authored.weaponId + 1U, authored.equipmentId, authored.variantId, 0);
    const MapLuaItemEntry mortar   = AlchemistMortarFromSeed(mainRows);

    // Manual off-hand equip.
    const auto equipped = RunEquipmentRequest(mortar, static_cast<std::uint8_t>(bahamut::ClassId::Alc), 0, 50, 1);
    REQUIRE(equipped.result.Succeeded());
    REQUIRE(equipped.character.has_value());
    REQUIRE(equipped.saved.has_value());
    CHECK(equipped.character->appearance.GetId(CharacterAppearanceSlot::OffHand) == normal);
    CHECK(equipped.character->appearance.GetId(CharacterAppearanceSlot::SpOffHand) == special);
    CHECK(LastEmittedAppearanceId(equipped.result, CharacterAppearanceSlot::OffHand) == normal);
    CHECK(LastEmittedAppearanceId(equipped.result, CharacterAppearanceSlot::SpOffHand) == special);
    CHECK(equipped.saved->appearance.GetId(CharacterAppearanceSlot::OffHand) == normal);

    // The other paths run with the mortar already stored (login reconstruction), restored
    // with a class (remembered gearset) or leaving with the class or the slot, and none of
    // them issues an Alchemist off-hand equip of its own.
    enum class Scenario
    {
        LoginOnly,
        Unequip,
        ClassExit,
        ClassEnter,
    };
    for (const Scenario scenario : { Scenario::LoginOnly, Scenario::Unequip, Scenario::ClassExit, Scenario::ClassEnter })
    {
        CAPTURE(static_cast<int>(scenario));
        const bool startsAlchemist = scenario != Scenario::ClassEnter;
        const bool storesMortar    = startsAlchemist;
        auto       character       = MakeCharacterWithTwoNormalItems();
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Alc, 12));
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Pug, 12));
        const bahamut::ClassId startClass   = startsAlchemist ? bahamut::ClassId::Alc : bahamut::ClassId::Pug;
        character.parameters.mainSkill      = startClass;
        character.parameters.mainSkillLevel = 12;
        character.hotbar.classId            = startClass;
        character.activeEquipment.classId   = startClass;
        if (storesMortar)
        {
            // Item 6002 is the mortar; the stale graphics are discarded on session begin.
            character.activeEquipment.entries = { { 1, 5002, 6002, std::size_t{ 1 } } };
        }
        character.appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::OffHand)]   = 0;
        character.appearance.appearanceIds[static_cast<std::size_t>(CharacterAppearanceSlot::SpOffHand)] = 0;
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        dbInterface.db.onSelect(
            std::string(kGetCharacterAttributeAllocationSql),
            { "strength_spent", "vitality_spent", "dexterity_spent", "intelligence_spent", "mind_spent", "piety_spent" },
            {});
        auto              zones = MakeZoneRegistry();
        FakeMapLuaRuntime lua;
        MapLuaItemEntry   storedMortar = mortar;
        storedMortar.itemId            = 6002;
        lua.itemDataEntries.push_back(storedMortar);
        MapLuaItemEntry pestle = mortar;
        pestle.itemId          = 6001;
        pestle.equipPoint      = 39;
        pestle.graphicWeaponId = 750;
        MapLuaRuntimeAction change;
        change.kind = MapLuaRuntimeActionKind::PlayerChangeEquipment;
        switch (scenario)
        {
            case Scenario::LoginOnly:
                break;
            case Scenario::Unequip:
                change.inventorySlot = 1;
                change.hasSourceItem = false;
                break;
            case Scenario::ClassExit:
            {
                // Equipping a Pugilist weapon leaves the Alchemist class. The weapon authors no
                // off-hand model (and item 6001 is outside the fist-pair id range), so a
                // nonzero off-hand here would be the mortar's graphic left behind.
                auto hora   = PugilistWeaponFromSeed(4020001U, mainRows, {}, false);
                hora.itemId = 6001;
                lua.itemDataEntries.push_back(hora);
                change.inventorySlot       = 0;
                change.hasSourceItem       = true;
                change.sourceItemPackageId = kCharacterItemPackageNormal;
                change.sourceItemSlot      = 0;
                break;
            }
            case Scenario::ClassEnter:
                // An Alchemist tool brings the Alchemist gearset, mortar included, back.
                lua.itemDataEntries.push_back(pestle);
                change.inventorySlot       = 0;
                change.hasSourceItem       = true;
                change.sourceItemPackageId = kCharacterItemPackageNormal;
                change.sourceItemSlot      = 0;
                break;
        }
        if (scenario != Scenario::LoginOnly)
        {
            lua.runtimeActionHook = MapLuaHookKind::OnLogin;
            lua.runtimeActions    = { change };
        }
        SeededMapRuntime runtime(zones, lua);
        auto             control = runtime.ProcessSessionBegin({ character.id, true });
        REQUIRE(control.Succeeded());

        // Session begin alone rebuilds the appearance from the stored gearset.
        const auto* begun = runtime.Sessions().GetSession(character.id);
        REQUIRE((begun != nullptr && begun->character.has_value()));
        CHECK(begun->character->appearance.GetId(CharacterAppearanceSlot::OffHand) == (storesMortar ? normal : 0U));
        CHECK(begun->character->appearance.GetId(CharacterAppearanceSlot::SpOffHand) == (storesMortar ? special : 0U));
        if (scenario == Scenario::LoginOnly)
        {
            continue;
        }

        dbInterface.db.onSelect(
            std::string(kGetCharacterHotbarSql),
            { "hotbar_slot", "command_id", "recast_time" },
            {});
        if (scenario == Scenario::ClassEnter)
        {
            dbInterface.db.onSelect(
                std::string(kGetCharacterEquipmentSql),
                { "equip_slot", "item_instance_id" },
                { { static_cast<std::int64_t>(1), static_cast<std::uint64_t>(5002) } });
        }
        else if (scenario == Scenario::ClassExit)
        {
            dbInterface.db.onSelect(
                std::string(kGetCharacterEquipmentSql),
                { "equip_slot", "item_instance_id" },
                {});
        }
        const auto login = BuildLanguageCodePacket(character.id, 1);
        REQUIRE(login.has_value());
        const auto bytes = MakeStream({ *login });
        REQUIRE(bytes.has_value());
        const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
        REQUIRE(result.Succeeded());
        const auto* session = runtime.Sessions().GetSession(character.id);
        REQUIRE((session != nullptr && session->character.has_value()));
        const bool endsAlchemist  = scenario != Scenario::ClassExit;
        const bool endsWithMortar = scenario == Scenario::ClassEnter;
        CHECK(session->character->parameters.mainSkill == (endsAlchemist ? bahamut::ClassId::Alc : bahamut::ClassId::Pug));
        CHECK(session->character->appearance.GetId(CharacterAppearanceSlot::OffHand) == (endsWithMortar ? normal : 0U));
        CHECK(session->character->appearance.GetId(CharacterAppearanceSlot::SpOffHand) == (endsWithMortar ? special : 0U));
        CHECK(LastEmittedAppearanceId(result, CharacterAppearanceSlot::OffHand) == (endsWithMortar ? normal : 0U));
        CHECK(LastEmittedAppearanceId(result, CharacterAppearanceSlot::SpOffHand) == (endsWithMortar ? special : 0U));
    }
}

TEST_CASE("gathering class action publishes contextual commands after saving", "[map][inventory][gathering][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (const auto classId : { bahamut::ClassId::Min, bahamut::ClassId::Btn, bahamut::ClassId::Thm, bahamut::ClassId::Fsh })
    {
        for (const bool failSave : { false, true })
        {
            CAPTURE(classId, failSave);
            auto character     = MakeCharacter();
            character.playTime = 1;
            if (classId == bahamut::ClassId::Thm)
            {
                character.parameters.mainSkill = bahamut::ClassId::Min;
                REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Min, 17));
            }
            REQUIRE(character.classLevels.SetLevelForClassId(classId, 12));
            character.hotbar.classId = character.parameters.mainSkill;
            bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
            auto                                                      zones = MakeZoneRegistry();
            FakeMapLuaRuntime                                         lua;
            lua.runtimeActionHook = MapLuaHookKind::OnLogin;
            MapLuaRuntimeAction changeClass;
            changeClass.kind          = MapLuaRuntimeActionKind::PlayerSetClassJob;
            changeClass.playerClassId = bahamut::ClassIdValue<std::uint8_t>(classId);
            lua.runtimeActions        = { changeClass };
            SeededMapRuntime runtime(zones, lua);
            auto             control = runtime.ProcessSessionBegin({ character.id, true });
            REQUIRE(control.Succeeded());
            const auto* session = runtime.Sessions().GetSession(character.id);
            REQUIRE(session != nullptr);
            REQUIRE(session->character.has_value());
            const auto before      = *session->character;
            const auto classWrites = dbInterface.db.callsMatching(kSavePlayerClassJobSql).size();
            if (failSave)
            {
                dbInterface.db.onFailureOnce(std::string(kSavePlayerClassJobSql), 1);
            }
            const auto login = BuildLanguageCodePacket(character.id, 1);
            REQUIRE(login.has_value());
            const auto bytes = MakeStream({ *login });
            REQUIRE(bytes.has_value());
            const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
            CHECK(result.Succeeded() == !failSave);
            CHECK(dbInterface.db.callsMatching(kSavePlayerClassJobSql).size() == classWrites + 1);
            const auto reloaded = LoadCharacterCore(character.id);
            REQUIRE(reloaded.Succeeded());
            if (failSave)
            {
                CHECK(result.characterRepositoryError == CharacterRepositoryError::QueryFailed);
                CHECK(result.clientSends.empty());
                CheckZoneInContextualCommands(
                    result.zoneInClientSends,
                    before.parameters.mainSkill == bahamut::ClassId::Min ? kCharacterHotbarCommandPrefix | gathering::kCommandMine : 0U,
                    0);
                CHECK(session->character->parameters.mainSkill == before.parameters.mainSkill);
                CHECK(session->character->parameters.mainSkillLevel == before.parameters.mainSkillLevel);
                CHECK(session->character->currentJob == before.currentJob);
                CHECK(session->character->hotbar.classId == before.hotbar.classId);
                CHECK(session->character->appearance.appearanceIds == before.appearance.appearanceIds);
                CHECK(reloaded.character->parameters.mainSkill == before.parameters.mainSkill);
            }
            else
            {
                CHECK(session->character->parameters.mainSkill == classId);
                CHECK(session->character->hotbar.classId == classId);
                CHECK(reloaded.character->parameters.mainSkill == classId);
                const std::uint32_t primaryCommand = classId == bahamut::ClassId::Min
                                                         ? kCharacterHotbarCommandPrefix | gathering::kCommandMine
                                                     : classId == bahamut::ClassId::Btn
                                                         ? kCharacterHotbarCommandPrefix | gathering::kCommandLog
                                                         : 0U;
                CheckContextualCommandPacket(
                    result.clientSends,
                    primaryCommand,
                    0);
            }
        }
    }
}

TEST_CASE("gathering offhand changes publish contextual commands after saving", "[map][inventory][gathering][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (const auto classId : { bahamut::ClassId::Min, bahamut::ClassId::Btn })
    {
        for (const bool remove : { false, true })
        {
            for (const bool failSave : { false, true })
            {
                CAPTURE(classId, remove, failSave);
                auto character                 = MakeCharacterWithItemPackage();
                character.playTime             = 1;
                character.parameters.mainSkill = classId;
                REQUIRE(character.classLevels.SetLevelForClassId(classId, 17));
                character.hotbar.classId          = classId;
                character.activeEquipment.classId = classId;
                if (remove)
                {
                    character.activeEquipment.entries = { { 1, 5001, 6001, std::size_t{ 0 } } };
                }
                bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
                auto                                                      zones = MakeZoneRegistry();
                FakeMapLuaRuntime                                         lua;
                lua.runtimeActionHook = MapLuaHookKind::OnLogin;
                MapLuaItemEntry tool;
                tool.itemId             = 6001;
                tool.category           = "Normal/ToolItem";
                tool.mainSkill          = bahamut::ClassIdValue(classId);
                tool.kind               = classId == bahamut::ClassId::Min ? 6104 : 6106;
                tool.isEquipment        = true;
                tool.compatibility      = 1004;
                tool.equipPoint         = 40;
                tool.graphicWeaponId    = 80;
                tool.graphicEquipmentId = 1;
                lua.itemData            = tool;
                MapLuaRuntimeAction change;
                change.kind                = MapLuaRuntimeActionKind::PlayerChangeEquipment;
                change.inventorySlot       = 1;
                change.hasSourceItem       = !remove;
                change.sourceItemPackageId = kCharacterItemPackageNormal;
                change.sourceItemSlot      = 0;
                lua.runtimeActions         = { change };
                SeededMapRuntime runtime(zones, lua);
                auto             control = runtime.ProcessSessionBegin({ character.id, true });
                REQUIRE(control.Succeeded());
                const auto* session = runtime.Sessions().GetSession(character.id);
                REQUIRE(session != nullptr);
                REQUIRE(session->character.has_value());
                const auto before          = *session->character;
                const auto equipmentSql    = remove ? kUnequipCharacterInventoryItemSql : kEquipCharacterInventoryItemSql;
                const auto equipmentWrites = dbInterface.db.callsMatching(equipmentSql).size();
                const auto classWrites     = dbInterface.db.callsMatching(kSavePlayerClassJobSql).size();
                const auto rollbacks       = dbInterface.db.callsMatching("ROLLBACK").size();
                if (failSave)
                {
                    dbInterface.db.onFailureOnce(std::string(kSaveCharacterEquipmentAppearanceSql), 1);
                }
                const auto login = BuildLanguageCodePacket(character.id, 1);
                REQUIRE(login.has_value());
                const auto bytes = MakeStream({ *login });
                REQUIRE(bytes.has_value());
                const auto result = RunControlThenClientStream(runtime, std::move(control), *bytes);
                CHECK(result.Succeeded() == !failSave);
                CHECK(dbInterface.db.callsMatching(equipmentSql).size() == equipmentWrites + 1);
                CHECK(dbInterface.db.callsMatching(kSavePlayerClassJobSql).size() == classWrites);
                CHECK(dbInterface.db.callsMatching("ROLLBACK").size() == rollbacks + (failSave ? 1 : 0));
                const auto reloaded = LoadCharacterCore(character.id);
                REQUIRE(reloaded.Succeeded());
                CHECK(session->character->parameters.mainSkill == classId);
                CHECK(reloaded.character->parameters.mainSkill == classId);
                const auto* normal      = FindCharacterPackage(*session->character, kCharacterItemPackageNormal);
                const auto* savedNormal = FindCharacterPackage(*reloaded.character, kCharacterItemPackageNormal);
                REQUIRE(normal != nullptr);
                REQUIRE(savedNormal != nullptr);
                REQUIRE(normal->items.size() == 1);
                REQUIRE(savedNormal->items.size() == 1);
                CHECK(normal->items[0].serverItemId == 5001);
                CHECK(normal->items[0].quantity == 1);
                CHECK(savedNormal->items[0].serverItemId == 5001);
                CHECK(savedNormal->items[0].quantity == 1);
                const bool offhandPresent = failSave ? remove : !remove;
                REQUIRE(session->character->activeEquipment.entries.size() == (offhandPresent ? 1 : 0));
                REQUIRE(reloaded.character->activeEquipment.entries.size() == (offhandPresent ? 1 : 0));
                if (offhandPresent)
                {
                    CHECK(session->character->activeEquipment.entries[0].equipSlot == 1);
                    CHECK(session->character->activeEquipment.entries[0].serverItemId == 5001);
                    CHECK(reloaded.character->activeEquipment.entries[0].equipSlot == 1);
                    CHECK(reloaded.character->activeEquipment.entries[0].serverItemId == 5001);
                }
                if (failSave)
                {
                    CHECK(result.characterRepositoryError == CharacterRepositoryError::QueryFailed);
                    CHECK(result.clientSends.empty());
                    CheckZoneInContextualCommands(
                        result.zoneInClientSends,
                        kCharacterHotbarCommandPrefix | (classId == bahamut::ClassId::Min ? gathering::kCommandMine : gathering::kCommandLog),
                        remove ? kCharacterHotbarCommandPrefix | (classId == bahamut::ClassId::Min ? gathering::kCommandQuarry : gathering::kCommandHarvest) : 0U);
                    CHECK(session->character->appearance.appearanceIds == before.appearance.appearanceIds);
                    CHECK(reloaded.character->appearance.appearanceIds == before.appearance.appearanceIds);
                }
                else
                {
                    const auto& packet = CheckContextualCommandPacket(
                        result.clientSends,
                        kCharacterHotbarCommandPrefix | (classId == bahamut::ClassId::Min ? gathering::kCommandMine : gathering::kCommandLog),
                        remove ? 0U : kCharacterHotbarCommandPrefix | (classId == bahamut::ClassId::Min ? gathering::kCommandQuarry : gathering::kCommandHarvest));
                    CHECK(&packet == &result.clientSends.back());
                }
            }
        }
    }
}

void TestLoginRuntimeGroupsLuaItemPackageOperationActions()
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithTwoNormalItems());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction removeItem;
    removeItem.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItem;
    removeItem.itemPackageId = bahamut::map::kCharacterItemPackageNormal;
    removeItem.itemId        = 6001;
    removeItem.quantity      = 1;
    removeItem.quality       = 1;

    bahamut::map::MapLuaRuntimeAction addItem;
    addItem.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem;
    addItem.itemPackageId = bahamut::map::kCharacterItemPackageNormal;
    addItem.itemId        = 6003;
    addItem.quantity      = 3;
    addItem.quality       = 1;

    luaRuntime.runtimeActions = { removeItem, addItem };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua grouped item setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua grouped item stream should build");

    const auto before = bahamut::map::LoadCharacterCore(0x100);
    BAHAMUT_REQUIRE((before.Succeeded() && before.character.has_value()), "item allocation should load its saved namespace floor");
    const std::uint64_t expectedNewServerItemId = before.character->nextGeneratedServerItemIdFloor;

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const std::size_t thirdItemOffset = 2 * bahamut::protocol::map::kInventoryItemRecordSize;
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua grouped item stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 5, "login Lua grouped items should send one inventory envelope");

    BAHAMUT_REQUIRE((expectedNewServerItemId >> 32) == 0x100, "item allocation should stay within the character namespace");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "login Lua grouped items should begin inventory once");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "login Lua grouped items should begin package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX08), "login Lua grouped items should list final package once");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, 0x08) == 1, "login Lua grouped items should persist reduced first stack in packet");
    BAHAMUT_REQUIRE(ReadUInt64At(result.clientSends[2].payload, thirdItemOffset) == expectedNewServerItemId, "login Lua grouped items should include added server item id");
    BAHAMUT_REQUIRE(ReadUInt32At(result.clientSends[2].payload, thirdItemOffset + 0x08) == 3, "login Lua grouped items should include added quantity");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[3], bahamut::protocol::MapServerOpcode::InventorySetEnd), "login Lua grouped items should end package update");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[4], bahamut::protocol::MapServerOpcode::InventoryEndChange), "login Lua grouped items should end inventory once");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == 2, "login Lua grouped items should persist both operations");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].kind == bahamut::map::ItemChangeKind::UpdateItemQuantity, "login Lua grouped items should persist quantity first");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].kind == bahamut::map::ItemChangeKind::AddItem, "login Lua grouped items should persist add second");
}

TEST_CASE("Login runtime groups Lua item package operation actions", "[map][map-runtime-inventory]")
{
    TestLoginRuntimeGroupsLuaItemPackageOperationActions();
}

TEST_CASE("Login runtime routes Lua shop sell actions", "[map][map-runtime-inventory]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithTwoNormalItems());
    bahamut::map::ZoneRegistry                                zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime                                         luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addCurrency;
    addCurrency.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem;
    addCurrency.itemPackageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    addCurrency.itemId        = 1000001;
    addCurrency.quantity      = 20;
    addCurrency.quality       = 1;

    bahamut::map::MapLuaRuntimeAction removeSlot;
    removeSlot.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageRemoveItemAtSlot;
    removeSlot.itemPackageId = bahamut::map::kCharacterItemPackageNormal;
    removeSlot.inventorySlot = 0;
    removeSlot.quantity      = 2;

    bahamut::map::MapLuaRuntimeAction message;
    message.kind             = bahamut::map::MapLuaRuntimeActionKind::SendGameMessage;
    message.actorId          = 0x100;
    message.textOwnerActorId = bahamut::map::kWorldMasterActorId;
    message.textId           = 25075;
    message.log              = bahamut::protocol::map::kMessageTypeSystem;
    message.luaParams        = {
        LuaNumber(8040001),
        LuaNumber(1),
        LuaNumber(2),
        LuaNumber(20)
    };

    luaRuntime.runtimeActions = { addCurrency, removeSlot, message };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua shop sell setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua shop sell stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua shop sell stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua shop sell should keep loaded character");
    BAHAMUT_REQUIRE(result.clientSends.size() == 10, "login Lua shop sell should send inventory envelope and message");

    const auto currencyPackage = std::find_if(
        session->character->itemPackages.begin(),
        session->character->itemPackages.end(),
        [](const bahamut::map::CharacterItemPackage& itemPackage)
        {
            return itemPackage.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals;
        });
    const auto normalPackage = std::find_if(
        session->character->itemPackages.begin(),
        session->character->itemPackages.end(),
        [](const bahamut::map::CharacterItemPackage& itemPackage)
        {
            return itemPackage.packageId == bahamut::map::kCharacterItemPackageNormal;
        });

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "login Lua shop sell should begin inventory change");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[8], bahamut::protocol::MapServerOpcode::InventoryEndChange), "login Lua shop sell should end inventory change before message");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[9], bahamut::protocol::MapServerOpcode::GameMessageWithActor4), "login Lua shop sell should emit sell success message");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[9].payload, bahamut::protocol::map::kGameMessageWithActorTextIdOffset) == 25075, "login Lua shop sell should write sell text id");
    BAHAMUT_REQUIRE(currencyPackage != session->character->itemPackages.end(), "login Lua shop sell should keep currency package");
    BAHAMUT_REQUIRE(currencyPackage->items.size() == 1, "login Lua shop sell should add currency item");
    BAHAMUT_REQUIRE(currencyPackage->items[0].itemId == 1000001, "login Lua shop sell should add gil");
    BAHAMUT_REQUIRE(currencyPackage->items[0].quantity == 20, "login Lua shop sell should add sell payout");
    BAHAMUT_REQUIRE(normalPackage != session->character->itemPackages.end(), "login Lua shop sell should keep normal package");
    BAHAMUT_REQUIRE(normalPackage->items.size() == 1, "login Lua shop sell should remove sold slot");
    BAHAMUT_REQUIRE(normalPackage->items[0].serverItemId == 5002, "login Lua shop sell should shift normal package");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == 3, "login Lua shop sell should persist add, remove, and shift");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals, "login Lua shop sell should persist currency package");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[0].item.quantity == 20, "login Lua shop sell should persist payout quantity");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].packageId == bahamut::map::kCharacterItemPackageNormal, "login Lua shop sell should persist normal package remove");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db)[1].slot == 0, "login Lua shop sell should persist sold slot");
}

TEST_CASE("Login runtime stops on Lua item package action failure", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addItem;
    addItem.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem;
    addItem.itemPackageId = 0x1234;
    addItem.itemId        = 6003;
    addItem.quantity      = 1;
    addItem.quality       = 1;

    luaRuntime.runtimeActions = { addItem };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua item package failure setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua item package failure stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua item package failure should stop runtime");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua item package failure should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "login Lua item package failure should report action failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action ItemPackageAddItem", 0) == 0, "login Lua item package failure should name failed action");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua item package failure should not keep partial client sends");
}

TEST_CASE("Login runtime stops on Lua item package persistence failure", "[map][map-runtime-inventory]")
{
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(MakeCharacterWithTwoNormalItems());
    characterInterface.db.onFailure(std::string(bahamut::map::kInsertCharacterInventoryItemSql), 1);

    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addItem;
    addItem.kind          = bahamut::map::MapLuaRuntimeActionKind::ItemPackageAddItem;
    addItem.itemPackageId = bahamut::map::kCharacterItemPackageNormal;
    addItem.itemId        = 6003;
    addItem.quantity      = 1;
    addItem.quality       = 1;

    luaRuntime.runtimeActions = { addItem };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua item persistence failure setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua item persistence failure stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua item persistence failure should stop runtime");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua item persistence failure should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.characterRepositoryError == bahamut::map::CharacterRepositoryError::QueryFailed, "login Lua item persistence failure should preserve repository error");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action ItemPackageAddItem", 0) == 0, "login Lua item persistence failure should name failed action");
    BAHAMUT_REQUIRE(SavedItemChangeCalls(characterInterface.db).size() == 1, "login Lua item persistence failure should attempt one save");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua item persistence failure should not keep partial client sends");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua item persistence failure should keep the loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->itemPackages[0].items.size() == 2), "login Lua item persistence failure should roll back the in-memory add");
}

TEST_CASE("Login runtime routes Lua status effect add action", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacterWithStatusEffects());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addStatus;
    addStatus.kind            = bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd;
    addStatus.statusEffectId  = 223130;
    addStatus.statusTier      = 3;
    addStatus.statusMagnitude = 99;
    addStatus.statusDuration  = 60;
    addStatus.statusTick      = 3000;

    luaRuntime.runtimeActions = { addStatus };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua status add setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua status add stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua status add stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "login Lua status add should send status and timer packets");

    const std::optional<PropertyView> shownTime =
        FindProperty(result.clientSends[1], "charaWork.statusShownTime[2]");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorStatus), "login Lua status add should send SetActorStatus");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x00) == 2, "login Lua status add should use first open status slot");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x02) == 23130, "login Lua status add should write client status id");
    BAHAMUT_REQUIRE((shownTime.has_value() && shownTime->size == sizeof(std::uint32_t)), "login Lua status add should send shown time property");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua status add should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects.size() == 3), "login Lua status add should update status state");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[2].statusId == 223130), "login Lua status add should retain status id");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[2].tier == 3), "login Lua status add should retain status tier");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[2].magnitude == 99), "login Lua status add should retain status magnitude");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[2].tick == 3000), "login Lua status add should retain status tick");
}

TEST_CASE("Login runtime routes Lua status effect remove action", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacterWithStatusEffects());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction removeStatus;
    removeStatus.kind           = bahamut::map::MapLuaRuntimeActionKind::StatusEffectRemove;
    removeStatus.statusEffectId = 223140;

    luaRuntime.runtimeActions = { removeStatus };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua status remove setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua status remove stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua status remove stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 2, "login Lua status remove should send status and timer packets");

    const std::optional<PropertyView> shownTime =
        FindProperty(result.clientSends[1], "charaWork.statusShownTime[1]");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorStatus), "login Lua status remove should send SetActorStatus");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x00) == 1, "login Lua status remove should clear existing status slot");
    BAHAMUT_REQUIRE(ReadUInt16At(result.clientSends[0].payload, 0x02) == 0, "login Lua status remove should zero status id");
    BAHAMUT_REQUIRE((shownTime.has_value() && ReadUInt32At(result.clientSends[1].payload, shownTime->valueOffset) == 0), "login Lua status remove should zero shown time");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua status remove should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects.size() == 1), "login Lua status remove should update status state");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[0].statusId == 223129), "login Lua status remove should keep remaining status");
}

TEST_CASE("Login runtime routes Lua status effect replace action", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacterWithStatusEffects());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction replaceStatus;
    replaceStatus.kind                      = bahamut::map::MapLuaRuntimeActionKind::StatusEffectReplace;
    replaceStatus.statusEffectId            = 223129;
    replaceStatus.replacementStatusEffectId = 223131;
    replaceStatus.statusTier                = 4;
    replaceStatus.statusMagnitude           = 88;
    replaceStatus.statusDuration            = 120;

    luaRuntime.runtimeActions = { replaceStatus };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua status replace setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua status replace stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua status replace stream should process");
    BAHAMUT_REQUIRE(result.clientSends.size() == 3, "login Lua status replace should send clear, status, and timer packets");

    const std::optional<PropertyView> shownTime =
        FindProperty(result.clientSends[2], "charaWork.statusShownTime[0]");

    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[0], bahamut::protocol::MapServerOpcode::SetActorStatus), "login Lua status replace should send clear SetActorStatus");
    BAHAMUT_REQUIRE(HasOpcode(result.clientSends[1], bahamut::protocol::MapServerOpcode::SetActorStatus), "login Lua status replace should send replacement SetActorStatus");
    BAHAMUT_REQUIRE((ReadUInt16At(result.clientSends[0].payload, 0x00) == 0 && ReadUInt16At(result.clientSends[0].payload, 0x02) == 0), "login Lua status replace should clear old slot");
    BAHAMUT_REQUIRE((ReadUInt16At(result.clientSends[1].payload, 0x00) == 0 && ReadUInt16At(result.clientSends[1].payload, 0x02) == 23131), "login Lua status replace should set replacement status");
    BAHAMUT_REQUIRE((shownTime.has_value() && shownTime->size == sizeof(std::uint32_t)), "login Lua status replace should send shown time property");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value()), "login Lua status replace should keep loaded character");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects.size() == 2), "login Lua status replace should preserve status count");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[0].statusId == 223131), "login Lua status replace should update status id");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[0].tier == 4), "login Lua status replace should update status tier");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[0].magnitude == 88), "login Lua status replace should update status magnitude");
    BAHAMUT_REQUIRE((session != nullptr && session->character->statusEffects[1].statusId == 223140), "login Lua status replace should leave other statuses intact");
}

TEST_CASE("Login runtime routes Lua status effect update action", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacterWithStatusEffects());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction update;
    update.kind               = bahamut::map::MapLuaRuntimeActionKind::StatusEffectUpdate;
    update.statusEffectId     = 23129;
    update.statusUpdateField  = bahamut::map::MapLuaStatusUpdateField::Magnitude;
    update.statusUpdateValue  = 777;
    luaRuntime.runtimeActions = { update };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "login Lua status update setup packets should build");
    const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua status update stream should build");
    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "login Lua status update stream should process");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->statusEffects.front().magnitude == 777), "login Lua status update should update live status state");
}

TEST_CASE("Login runtime rejects stale Lua status effect update action", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacterWithStatusEffects());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction update;
    update.kind               = bahamut::map::MapLuaRuntimeActionKind::StatusEffectUpdate;
    update.statusEffectId     = 23199;
    update.statusUpdateField  = bahamut::map::MapLuaStatusUpdateField::Duration;
    update.statusUpdateValue  = 777;
    luaRuntime.runtimeActions = { update };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "login stale Lua status update setup packets should build");
    const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login stale Lua status update stream should build");
    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(!result.Succeeded(), "login stale Lua status update should reject the runtime action");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login stale Lua status update should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "login stale Lua status update should report action failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action StatusEffectUpdate", 0) == 0, "login stale Lua status update should identify the failed action");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login stale Lua status update should not emit client packets");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->statusEffects[0].duration == 30), "login stale Lua status update should leave live state unchanged");
}

TEST_CASE("Login runtime drops stale identified Lua status effect update action", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacterWithStatusEffects());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;
    bahamut::map::MapLuaRuntimeAction update;
    update.kind                             = bahamut::map::MapLuaRuntimeActionKind::StatusEffectUpdate;
    update.statusEffectId                   = 23129;
    update.statusUpdateField                = bahamut::map::MapLuaStatusUpdateField::Magnitude;
    update.statusUpdateValue                = 999;
    update.statusExpectedInstanceGeneration = 999;
    update.statusUpdateHasIdentity          = true;
    luaRuntime.runtimeActions               = { update };
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "login identified stale status setup packets should build");
    const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login identified stale status stream should build");
    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    const bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE(result.Succeeded(), "identified stale Lua status update should be dropped");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && session->character->statusEffects.front().magnitude == 42), "identified stale Lua status update should preserve live state");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "identified stale Lua status update should not emit packets");
}

TEST_CASE("Login runtime drops stale status actions after a same applied-at re-add", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacterWithStatusEffects());
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime              luaRuntime;
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    const std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);
    BAHAMUT_REQUIRE(login.has_value(), "status ABA setup packets should build");
    const std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "status ABA stream should build");
    const bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(0x100);
    BAHAMUT_REQUIRE((result.Succeeded() && session != nullptr && session->character.has_value()), "status ABA login should complete with a live session");

    const bahamut::map::EffectId      effectId  = bahamut::map::ToEffectId(23129);
    const bahamut::map::StatusEffect* oldEffect = session->statusEffects.Get(effectId);
    BAHAMUT_REQUIRE((oldEffect != nullptr && oldEffect->instanceGeneration != 0), "loaded status should have an instance generation");
    const std::uint64_t                       oldAppliedAt  = oldEffect->appliedAt;
    const std::uint64_t                       oldGeneration = oldEffect->instanceGeneration;
    const bahamut::map::CharacterStatusEffect row           = session->character->statusEffects.front();

    const bahamut::map::EventRuntimeResult removeResult = runtime.RemoveActorStatusEffect(
        0x100,
        0x100,
        223129,
        oldGeneration,
        false);
    session->character->statusEffects.push_back(row);
    bahamut::map::StatusEffect replacement =
        bahamut::map::StatusEffect::FromCharacterRow(row, oldAppliedAt);
    session->statusEffects.Add(std::move(replacement));
    const bahamut::map::StatusEffect* newEffect = session->statusEffects.Get(effectId);
    BAHAMUT_REQUIRE((removeResult.Succeeded() && newEffect != nullptr && newEffect->instanceGeneration != oldGeneration && newEffect->appliedAt == oldAppliedAt), "same-timestamp status re-add should get a fresh generation");

    const bahamut::map::EventRuntimeResult staleUpdate = runtime.UpdateActorStatusEffect(
        0x100,
        0x100,
        223129,
        bahamut::map::MapLuaStatusUpdateField::Magnitude,
        999,
        oldGeneration,
        true);
    const bahamut::map::EventRuntimeResult staleReplace = runtime.ReplaceActorStatusEffect(
        0x100,
        0x100,
        223129,
        223131,
        4,
        999,
        120,
        oldGeneration,
        true);
    const bahamut::map::EventRuntimeResult staleRemove = runtime.RemoveActorStatusEffect(
        0x100,
        0x100,
        223129,
        oldGeneration,
        true);
    const bahamut::map::StatusEffect* live    = session->statusEffects.Get(effectId);
    const auto                        liveRow = std::find_if(
        session->character->statusEffects.begin(),
        session->character->statusEffects.end(),
        [](const bahamut::map::CharacterStatusEffect& candidate)
        {
            return candidate.statusId == 223129;
        });
    BAHAMUT_REQUIRE((staleUpdate.Succeeded() && staleReplace.Succeeded() && staleRemove.Succeeded()), "stale identified status actions should be dropped as successful no-ops");
    BAHAMUT_REQUIRE((live != nullptr && live->instanceGeneration != oldGeneration && live->magnitude == row.magnitude), "stale status actions must not mutate the re-added live effect");
    BAHAMUT_REQUIRE((liveRow != session->character->statusEffects.end() && liveRow->statusId == 223129), "stale replace/remove must preserve the re-added character row");

    const bahamut::map::CharacterStatusEffect zeroTimestampRow = *liveRow;
    const bahamut::map::StatusEffect*         currentEffect    = session->statusEffects.Get(effectId);
    BAHAMUT_REQUIRE(currentEffect != nullptr, "zero-timestamp status ABA setup should retain a live effect");
    const bahamut::map::EventRuntimeResult clearCurrent = runtime.RemoveActorStatusEffect(
        0x100,
        0x100,
        223129,
        currentEffect->instanceGeneration,
        false);
    session->character->statusEffects.push_back(zeroTimestampRow);
    bahamut::map::StatusEffect zeroTimestampReplacement =
        bahamut::map::StatusEffect::FromCharacterRow(zeroTimestampRow, 0);
    session->statusEffects.Add(std::move(zeroTimestampReplacement));
    const bahamut::map::StatusEffect*      zeroTimestampLive = session->statusEffects.Get(effectId);
    const bahamut::map::EventRuntimeResult staleZeroTimestampRemove =
        runtime.RemoveActorStatusEffect(
            0x100,
            0x100,
            223129,
            oldGeneration,
            true);
    const auto zeroTimestampRowLive = std::find_if(
        session->character->statusEffects.begin(),
        session->character->statusEffects.end(),
        [](const bahamut::map::CharacterStatusEffect& candidate)
        {
            return candidate.statusId == 223129;
        });
    BAHAMUT_REQUIRE((clearCurrent.Succeeded() && zeroTimestampLive != nullptr && zeroTimestampLive->appliedAt == 0 && zeroTimestampLive->instanceGeneration != oldGeneration), "zero-timestamp status ABA setup should assign a fresh generation");
    BAHAMUT_REQUIRE(staleZeroTimestampRemove.Succeeded(), "generation-only stale remove should be a successful no-op");
    BAHAMUT_REQUIRE(session->statusEffects.Get(effectId) != nullptr, "generation-only stale remove must preserve the zero-timestamp effect");
    BAHAMUT_REQUIRE((zeroTimestampRowLive != session->character->statusEffects.end() && zeroTimestampRowLive->statusId == 223129), "generation-only stale remove must preserve the character row");
}

TEST_CASE("Login runtime stops on Lua status effect action failure", "[map][map-runtime-inventory]")
{
    bahamut::test::TestChar characterFixture =
        bahamut::test::TestChar::Create(MakeCharacter());
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;
    luaRuntime.runtimeActionHook = bahamut::map::MapLuaHookKind::OnLogin;

    bahamut::map::MapLuaRuntimeAction addStatus;
    addStatus.kind           = bahamut::map::MapLuaRuntimeActionKind::StatusEffectAdd;
    addStatus.statusEffectId = 23129;
    addStatus.statusDuration = 60;

    luaRuntime.runtimeActions = { addStatus };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    std::optional<bahamut::protocol::SubPacket> login = BuildLanguageCodePacket(0x100, 1);

    BAHAMUT_REQUIRE(login.has_value(), "login Lua status failure setup packets should build");

    std::optional<std::vector<std::uint8_t>> bytes = MakeStream({ *login });
    BAHAMUT_REQUIRE(bytes.has_value(), "login Lua status failure stream should build");

    bahamut::map::MapRuntimeResult result = RunControlThenClientStream(
        runtime,
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ 0x100, true }),
        *bytes);

    BAHAMUT_REQUIRE(!result.Succeeded(), "login Lua status failure should stop runtime");
    BAHAMUT_REQUIRE(result.error == bahamut::map::MapRuntimeError::LuaRuntimeFailed, "login Lua status failure should report Lua runtime failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.error == bahamut::map::MapLuaRuntimeError::ActionFailed, "login Lua status failure should report action failure");
    BAHAMUT_REQUIRE(result.luaRuntimeStatus.message.rfind("failed to apply Lua runtime action StatusEffectAdd", 0) == 0, "login Lua status failure should name failed action");
    BAHAMUT_REQUIRE(result.clientSends.empty(), "login Lua status failure should not keep partial client sends");
}

TEST_CASE("Pack exhaustion saves inventory and equipment together", "[map][inventory][starter][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (const bool failUnlink : { true, false })
    {
        CharacterCore character        = MakeCharacter();
        character.parameters.mainSkill = bahamut::ClassId::Arc;
        character.currentJob           = bahamut::kNoClassId;
        for (CharacterItemPackage& package : character.itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal)
            {
                package.items = { { 8101, 3920016, 1, 1, std::nullopt, std::nullopt }, { 8102, 3920016, 55, 1, std::nullopt, std::nullopt } };
            }
        }
        character.activeEquipment.entries = { { 5, 8101, 3920016, 0 } };
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(character);
        ZoneRegistry                                              zones = MakeZoneRegistry();
        SeededMapRuntime                                          runtime(zones);
        PrimeLoggedInRuntime(runtime);
        MapSession* session = runtime.Sessions().GetSession(0x100);
        REQUIRE(session != nullptr);
        if (failUnlink)
        {
            dbInterface.db.onFailureOnce(std::string(kUnlinkCharacterInventoryEquipmentSql), 1);
        }
        const EventRuntimeResult removed = runtime.Inventory().ItemPackageRemoveItemAtSlot(
            0x100, 0x100, kCharacterItemPackageNormal, 0, 1);
        CHECK(removed.Succeeded() == !failUnlink);
        const CharacterItemPackage* normal = FindCharacterPackage(*session->character, kCharacterItemPackageNormal);
        REQUIRE(normal != nullptr);
        const CharacterLoadResult reloaded = LoadCharacterCore(0x100);
        REQUIRE(reloaded.Succeeded());
        const CharacterItemPackage* saved = FindCharacterPackage(*reloaded.character, kCharacterItemPackageNormal);
        REQUIRE(saved != nullptr);
        if (failUnlink)
        {
            CHECK(removed.clientSends.empty());
            REQUIRE(normal->items.size() == 2);
            CHECK(normal->items[0].serverItemId == 8101);
            CHECK(normal->items[0].quantity == 1);
            REQUIRE(session->character->activeEquipment.entries.size() == 1);
            CHECK(session->character->activeEquipment.entries[0].serverItemId == 8101);
            REQUIRE(saved->items.size() == 2);
            CHECK(reloaded.character->activeEquipment.entries[0].serverItemId == 8101);
        }
        else
        {
            REQUIRE(normal->items.size() == 1);
            CHECK(normal->items[0].serverItemId == 8102);
            CHECK(normal->items[0].quantity == 55);
            CHECK(session->character->activeEquipment.entries.empty());
            REQUIRE(saved->items.size() == 1);
            CHECK(saved->items[0].serverItemId == 8102);
            CHECK(reloaded.character->activeEquipment.entries.empty());
            CHECK(CountOpcode(removed.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
            CHECK(CountOpcode(removed.clientSends, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1);
            CHECK(CountOpcode(removed.clientSends, bahamut::protocol::MapServerOpcode::InventoryRemoveX01) == 2);
        }
    }
}

namespace
{

constexpr std::string_view kPartyLootLuaMarker = "ol:00000000000000000000000000000001:40000001:0000000000000001";

std::int32_t PartyLootLiveVar(const bahamut::map::CharacterCore& character, std::string_view name)
{
    const auto found = std::find_if(character.vars.begin(), character.vars.end(), [name](const auto& var)
                                    {
                                        return var.name == name;
                                    });
    return found == character.vars.end() ? 0 : found->value;
}

class PartyLootLuaScripts
{
public:
    PartyLootLuaScripts(std::string login, std::string zone = {}, bool warp = false)
    {
        std::random_device random;
        root = std::filesystem::temp_directory_path() /
               ("bahamut-party-loot-vars-" + std::to_string(random()) + "-" + std::to_string(random()));
        REQUIRE(std::filesystem::create_directory(root));
        REQUIRE(std::filesystem::create_directory(root / "globals"));
        REQUIRE(std::filesystem::create_directory(root / "zones"));
        REQUIRE(std::filesystem::create_directory(root / "zones/Lower_La_Noscea"));
        std::ofstream player(root / "globals/player.lua", std::ios::binary);
        player << "function onBeginLogin(player) end\nfunction onLogin(player)\n"
               << login << "\nend\n";
        REQUIRE(player.good());
        player.close();
        std::ofstream zoneFile(root / "zones/Lower_La_Noscea/Zone.lua", std::ios::binary);
        // Login dispatches an initial zone hook before the fixture's Warp.
        zoneFile << "local skipInitialZoneIn = " << (warp ? "true" : "false")
                 << "\nfunction onZoneIn(player, zone)\n"
                    "if skipInitialZoneIn then skipInitialZoneIn = false; return end\n"
                 << zone << "\nend\n";
        REQUIRE(zoneFile.good());
    }

    ~PartyLootLuaScripts()
    {
        // Only the exact files and empty directories created by this fixture.
        std::error_code error;
        std::filesystem::remove(root / "globals/player.lua", error);
        std::filesystem::remove(root / "zones/Lower_La_Noscea/Zone.lua", error);
        std::filesystem::remove(root / "zones/Lower_La_Noscea", error);
        std::filesystem::remove(root / "zones", error);
        std::filesystem::remove(root / "globals", error);
        std::filesystem::remove(root, error);
    }

    std::filesystem::path root;
};

class PartyLootRealHookRuntime final : public bahamut::map::IMapLuaRuntime
{
public:
    static std::vector<bahamut::map::MapLuaItemEntry> ItemCatalog()
    {
        bahamut::map::MapLuaItemEntry skin;
        skin.itemId   = 10007005U;
        skin.maxStack = 99U;
        return { skin };
    }

    explicit PartyLootRealHookRuntime(bahamut::lua::LuaHost& host)
    : real(host, std::vector<bahamut::map::MapLuaStaticActorEntry>{}, std::vector<bahamut::map::MapLuaStaticActorEntry>{}, ItemCatalog())
    {
    }

    bahamut::map::MapLuaRuntimeStatus CallPlayerHook(bahamut::map::MapLuaHookKind hook,
                                                     bahamut::map::MapSession&    session,
                                                     std::uint32_t                zone,
                                                     std::string_view             name) override
    {
        using namespace bahamut::map;
        if (warp && hook == MapLuaHookKind::OnLogin)
        {
            MapLuaRuntimeStatus result;
            result.executed    = true;
            result.hook        = hook;
            result.sessionId   = session.sessionId;
            result.characterId = session.ActorId();
            result.zoneId      = zone;
            MapLuaRuntimeAction action;
            action.kind          = MapLuaRuntimeActionKind::WorldManagerWarpToAetheryte;
            action.actorId       = session.ActorId();
            action.returnRequest = true;
            action.aetheryteId   = 1280001U;
            result.runtimeActions.push_back(action);
            return result;
        }
        return real.CallPlayerHook(hook, session, zone, name);
    }

    void SetPlayersInWorld(std::vector<bahamut::map::MapLuaPlayerInWorldEntry> players) override
    {
        real.SetPlayersInWorld(std::move(players));
    }

    std::optional<bahamut::map::MapLuaItemEntry> FindItemData(std::uint32_t id) const override
    {
        return real.FindItemData(id);
    }

    bool                            warp = false;
    bahamut::map::LuaHostMapRuntime real;
};

bahamut::test::TestChar MakePartyLootLuaCharacter()
{
    using namespace bahamut::map;
    auto character               = MakeCharacter();
    character.id                 = 0;
    character.name               = "Loot Lua Vars";
    character.playTime           = 1;
    character.homepoint          = 1280001U;
    character.unlockedAetherytes = { 1280001U };
    character.vars               = { { std::string(kPartyLootLuaMarker), 1, 0 }, { "ordinary", 4, 0 }, { BuildQuestCounterVarName(110001U, 0), 5, 0 } };
    character.scenarioQuests.clear();
    character.scenarioQuests.push_back({ 2, 110001U, "{}", 0, 0 });
    character.itemPackages.clear();
    character.activeEquipment.entries.clear();
    character.itemPackages.push_back({ kCharacterItemPackageNormal, {} });
    character.statusEffects.clear();
    return bahamut::test::TestChar::Create(std::move(character));
}

struct PartyLootLuaFixture
{
    PartyLootLuaFixture(std::string login, std::string zone = {}, bool warp = false)
    : character(MakePartyLootLuaCharacter())
    , scripts(std::move(login), std::move(zone), warp)
    , host(scripts.root)
    , lua(host)
    , zones(MakeZoneRegistry())
    , runtime(zones, lua)
    {
        lua.warp = warp;
        bahamut::map::AetheryteSpawnRegistry spawns;
        spawns.Install({ 1280001U, 23001U, { 10.0, 0.0, 10.0, 0.0 } });
        runtime.SetAetheryteSpawns(std::move(spawns));
        begin = runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ character.CharacterId(), true });
        REQUIRE(begin.Succeeded());
    }

    bahamut::map::MapRuntimeResult Login()
    {
        const auto packet = BuildLanguageCodePacket(character.CharacterId(), 1U);
        REQUIRE(packet.has_value());
        const auto bytes = MakeStream({ *packet });
        REQUIRE(bytes.has_value());
        return RunControlThenClientStream(runtime, std::move(begin), *bytes);
    }

    bahamut::map::MapSession& Session()
    {
        auto* session = runtime.Sessions().GetSession(character.CharacterId());
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }

    bahamut::test::TestChar        character;
    PartyLootLuaScripts            scripts;
    bahamut::lua::LuaHost          host;
    PartyLootRealHookRuntime       lua;
    bahamut::map::ZoneRegistry     zones;
    bahamut::map::SeededMapRuntime runtime;
    bahamut::map::MapRuntimeResult begin;
};

class PartyLootWarpDatabaseObservation final : public bahamut::db::Database
{
public:
    PartyLootWarpDatabaseObservation()
    : real_(&bahamut::db::GetDatabase())
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string&                          query,
                                                    const std::vector<bahamut::db::BoundValue>& parameters) override
    {
        queries.push_back(query);
        if (beforeQuery)
        {
            beforeQuery(query);
        }
        if (query == failQuery)
        {
            failQuery.clear();
            bahamut::db::detail::SetLastErrorNumber(1U);
            return nullptr;
        }
        auto result = real_->Execute(query, parameters);
        if (query == "COMMIT" && loseCommit && result)
        {
            loseCommit = false;
            bahamut::db::detail::SetLastErrorNumber(2013U);
            return nullptr;
        }
        return result;
    }

    std::string GetVersion() override
    {
        return real_->GetVersion();
    }

    std::string GetDriverVersion() override
    {
        return real_->GetDriverVersion();
    }

    std::vector<std::string>                queries;
    std::string                             failQuery;
    bool                                    loseCommit = false;
    std::function<void(const std::string&)> beforeQuery;

private:
    bahamut::db::Database* real_;
};

std::string PartyLootQuoted(std::string_view value)
{
    // These fixture strings contain no quotes or backslashes.
    REQUIRE(value.find_first_of("'\\") == std::string_view::npos);
    return "'" + std::string(value) + "'";
}

} // namespace

TEST_CASE("Party loot real Lua own player uses live and pending vars before copied world snapshot", "[map][party-loot][lua][map-runtime-inventory]")
{
    PartyLootLuaFixture                    fixture("_G.PARTY_LOOT_INITIAL = player:getCharVar('ordinary')\n"
                                                   "player:setCharVar('ordinary', 8)\n_G.PARTY_LOOT_PENDING_PLAYER = player:getCharVar('ordinary')\n"
                                                   "local quest = player:getQuest(110001)\nquest:setCharVar('ordinary', 9)\n"
                                                   "_G.PARTY_LOOT_PENDING_QUEST = quest:getCharVar('ordinary')\n"
                                                   "_G.PARTY_LOOT_LATEST_PLAYER = player:getCharVar('ordinary')\n");
    bahamut::map::MapLuaPlayerInWorldEntry stale;
    stale.actorId       = fixture.character.CharacterId();
    stale.zoneId        = 23001U;
    stale.characterVars = { { "ordinary", 99.0 }, { std::string(kPartyLootLuaMarker), 1.0 } };
    fixture.lua.real.SetPlayersInWorld({ stale });
    const auto captured = fixture.lua.real.CallPlayerHook(bahamut::map::MapLuaHookKind::OnLogin,
                                                          fixture.Session(),
                                                          23001U,
                                                          "sea0Field01");
    REQUIRE(captured.Succeeded());
    CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_INITIAL") == 4.0);
    CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_PENDING_PLAYER") == 8.0);
    CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_PENDING_QUEST") == 9.0);
    CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_LATEST_PLAYER") == 9.0);
    // This direct real-Lua capture does not drain persistence actions.
    CHECK(PartyLootLiveVar(*fixture.Session().character, "ordinary") == 4);
}

TEST_CASE("Party loot real Lua player and quest aliases refuse receipt writes and expiry", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    const std::string                suffix(kPartyLootLuaMarker.substr(3));
    const std::array<std::string, 3> names = { std::string(kPartyLootLuaMarker), "oL:" + suffix, std::string("\xc3\xb2l:") + suffix };
    for (const auto& name : names)
    {
        const std::array<std::string, 7> operations = {
            "player:setCharVar(" + PartyLootQuoted(name) + ", 0)",
            "player:setCharVar(" + PartyLootQuoted(name) + ", 7)",
            "player:incrementCharVar(" + PartyLootQuoted(name) + ", 1)",
            "player:setCharVarExpiration(" + PartyLootQuoted(name) + ", 1)",
            "quest:setCharVar(" + PartyLootQuoted(name) + ", 0)",
            "quest:setCharVar(" + PartyLootQuoted(name) + ", 7)",
            "quest:incrementCharVar(" + PartyLootQuoted(name) + ", 1)"
        };
        for (const auto& operation : operations)
        {
            INFO(name << " " << operation);
            PartyLootLuaFixture fixture("local quest = player:getQuest(110001)\n"
                                        "_G.PARTY_LOOT_PLAYER_READ = player:getCharVar(" +
                                        PartyLootQuoted(name) + ")\n"
                                                                "_G.PARTY_LOOT_QUEST_READ = quest:getCharVar(" +
                                        PartyLootQuoted(name) + ")\n" + operation);
            const auto          result = fixture.Login();
            REQUIRE_FALSE(result.Succeeded());
            CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_PLAYER_READ") == 0.0);
            CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_QUEST_READ") == 0.0);
            CHECK(PartyLootLiveVar(*fixture.Session().character, kPartyLootLuaMarker) == 1);
            const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
            REQUIRE(saved.Succeeded());
            CHECK(PartyLootLiveVar(*saved.character, kPartyLootLuaMarker) == 1);
            CHECK(PartyLootLiveVar(*saved.character, "ordinary") == 4);
        }
    }
}

TEST_CASE("Party loot real Lua normal Unicode and unchanged or absent noops remain accepted", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    const std::string   normal = "\xc3\xa9tude";
    PartyLootLuaFixture fixture("local quest = player:getQuest(110001)\n"
                                "player:setCharVar(" +
                                PartyLootQuoted(normal) + ", 4)\n"
                                                          "quest:incrementCharVar(" +
                                PartyLootQuoted(normal) + ", 2)\n"
                                                          "_G.PARTY_LOOT_UNICODE = player:getCharVar(" +
                                PartyLootQuoted(normal) + ")\n"
                                                          "player:setCharVar('ordinary', 4)\nplayer:setCharVar('absent', 0)\n");
    REQUIRE(fixture.Login().Succeeded());
    CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_UNICODE") == 6.0);
    CHECK(PartyLootLiveVar(*fixture.Session().character, normal) == 6);
    const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
    REQUIRE(saved.Succeeded());
    CHECK(PartyLootLiveVar(*saved.character, normal) == 6);
    CHECK(PartyLootLiveVar(*saved.character, kPartyLootLuaMarker) == 1);
}

TEST_CASE("Party loot actual Warp joins generic vars and preserves successful native write order", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    for (bool laterGeneric : { false, true })
    {
        const auto  counter = PartyLootQuoted(bahamut::map::BuildQuestCounterVarName(110001U, 0));
        std::string body    = "local quest = player:getQuest(110001)\n"
                              "player:setCharVar('ordinary', 7)\nplayer:setCharVar(" +
                              counter + ", 7)\n"
                                        "_G.PARTY_LOOT_BEFORE_NATIVE = player:getCharVar(" +
                              counter + ")\n"
                                        "quest:setCounter(0, 5)\n_G.PARTY_LOOT_AFTER_NATIVE = player:getCharVar(" +
                              counter + ")\n";
        if (laterGeneric)
        {
            body += "player:setCharVar(" + counter + ", 9)\n_G.PARTY_LOOT_LATER = player:getCharVar(" + counter + ")\n";
        }
        PartyLootLuaFixture              fixture({}, body, true);
        PartyLootWarpDatabaseObservation database;
        bool                             privateAtCommit = false;
        database.beforeQuery                             = [&](const std::string& query)
        {
            if (query == "COMMIT")
            {
                privateAtCommit = PartyLootLiveVar(*fixture.Session().character, "ordinary") == 4 &&
                                  PartyLootLiveVar(*fixture.Session().character, bahamut::map::BuildQuestCounterVarName(110001U, 0)) == 5;
            }
        };
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            REQUIRE(fixture.Login().Succeeded());
        }
        CHECK(privateAtCommit);
        CHECK(std::count(database.queries.begin(), database.queries.end(), "START TRANSACTION") == 1);
        CHECK(std::count(database.queries.begin(), database.queries.end(), "COMMIT") == 1);
        CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_BEFORE_NATIVE") == 7.0);
        CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_AFTER_NATIVE") == 5.0);
        if (laterGeneric)
        {
            CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_LATER") == 9.0);
        }
        CHECK(PartyLootLiveVar(*fixture.Session().character, "ordinary") == 7);
        CHECK(PartyLootLiveVar(*fixture.Session().character, bahamut::map::BuildQuestCounterVarName(110001U, 0)) == (laterGeneric ? 9 : 5));
        const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
        REQUIRE(saved.Succeeded());
        CHECK(PartyLootLiveVar(*saved.character, "ordinary") == 7);
        CHECK(PartyLootLiveVar(*saved.character, bahamut::map::BuildQuestCounterVarName(110001U, 0)) == (laterGeneric ? 9 : 5));
    }
}

TEST_CASE("Party loot rejected Lua counter does not suppress joined generic selection", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    const auto          name = bahamut::map::BuildQuestCounterVarName(110001U, 0);
    PartyLootLuaFixture fixture({}, "local quest = player:getQuest(110001)\nplayer:setCharVar(" + PartyLootQuoted(name) + ", 7)\n"
                                                                                                                          "local accepted = pcall(function() quest:setCounter(99, 5) end)\nassert(not accepted)\n"
                                                                                                                          "_G.PARTY_LOOT_SELECTED = player:getCharVar(" +
                                        PartyLootQuoted(name) + ")",
                                true);
    REQUIRE(fixture.Login().Succeeded());
    CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_SELECTED") == 7.0);
    CHECK(PartyLootLiveVar(*fixture.Session().character, name) == 7);
    const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
    REQUIRE(saved.Succeeded());
    CHECK(PartyLootLiveVar(*saved.character, name) == 7);
}

TEST_CASE("Party loot actual Warp rollback and lost save reply keep normal RAM private", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    for (int mode : { 0, 1, 2 })
    {
        PartyLootLuaFixture              fixture({}, "player:setCharVar('ordinary', 7)", true);
        PartyLootWarpDatabaseObservation database;
        if (mode == 0)
        {
            database.failQuery = std::string(bahamut::map::kSetGenericCharacterVarSql);
        }
        if (mode == 1)
        {
            database.failQuery = "COMMIT";
        }
        if (mode == 2)
        {
            database.loseCommit = true;
        }
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            REQUIRE_FALSE(fixture.Login().Succeeded());
        }
        CHECK(PartyLootLiveVar(*fixture.Session().character, "ordinary") == 4);
        CHECK(PartyLootLiveVar(*fixture.Session().character, kPartyLootLuaMarker) == 1);
        CHECK(fixture.Session().genericVarsUnknown == (mode != 0));
        CHECK(std::count(database.queries.begin(), database.queries.end(), "START TRANSACTION") == 1);
        CHECK(std::count(database.queries.begin(), database.queries.end(), "COMMIT") == (mode == 0 ? 0 : 1));
        const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
        REQUIRE(saved.Succeeded());
        CHECK(PartyLootLiveVar(*saved.character, "ordinary") == (mode == 2 ? 7 : 4));
    }
}

TEST_CASE("Party loot joined Warp refuses native quest and inventory transactions before their sinks", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    for (bool inventory : { false, true })
    {
        std::string                      native = inventory
                                                      ? "player:getItemPackage(0):addItem(10007005, 1, 1)"
                                                      : "player:getQuest(110001):transition({ milestone='party-loot:probe', cause='immediate', prog={from=0,to=1} })";
        PartyLootLuaFixture              fixture({}, "player:setCharVar('ordinary', 7)\n_G.PARTY_LOOT_SELECTED = player:getCharVar('ordinary')\n" + native, true);
        PartyLootWarpDatabaseObservation database;
        {
            bahamut::db::testing::ScopedDatabaseInstall scope(&database);
            REQUIRE_FALSE(fixture.Login().Succeeded());
        }
        CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_SELECTED") == 7.0);
        CHECK(PartyLootLiveVar(*fixture.Session().character, "ordinary") == 4);
        CHECK_FALSE(fixture.Session().genericVarsUnknown);
        CHECK(std::count(database.queries.begin(), database.queries.end(), "START TRANSACTION") == 1);
        CHECK(std::count(database.queries.begin(), database.queries.end(), "COMMIT") == 0);
        CHECK(std::count(database.queries.begin(), database.queries.end(), std::string(bahamut::map::kSaveQuestTransitionVarSql)) == 0);
        CHECK(std::count(database.queries.begin(), database.queries.end(), std::string(bahamut::map::kInsertCharacterInventoryItemSql)) == 0);
        const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
        REQUIRE(saved.Succeeded());
        CHECK(PartyLootLiveVar(*saved.character, "ordinary") == 4);
        CHECK(PartyLootLiveVar(*saved.character, bahamut::map::BuildQuestProgVarName(110001U)) == 0);
    }
}

TEST_CASE("Party loot normal reward retains native capacity and unique item refusal", "[map][party-loot][map-runtime-inventory]")
{
    using namespace bahamut::map;
    CharacterCore character;
    character.id = 1U;
    CharacterItemPackage normal{ kCharacterItemPackageNormal, {} };
    const auto           capacity = GetCharacterItemPackageCapacity(kCharacterItemPackageNormal);
    REQUIRE(capacity.has_value());
    for (std::uint16_t index = 0; index < *capacity; ++index)
    {
        normal.items.push_back({ 1000U + index, 10007005U, 99U, 1U });
    }
    character.itemPackages.push_back(normal);
    InventoryOperation operation;
    operation.itemId   = 10007005U;
    operation.quantity = 1U;
    operation.quality  = 1U;
    operation.maxStack = 99U;
    CHECK(ApplyInventoryOperations(character, character.id, std::span(&operation, 1U)).error == InventoryOperationError::Full);
    CHECK(character.itemPackages.front().items.size() == *capacity);
    character.itemPackages.front().items.resize(1U);
    operation.isRare = true; // native mutator policy control, not the released skin catalog
    CHECK(ApplyInventoryOperations(character, character.id, std::span(&operation, 1U)).error == InventoryOperationError::AlreadyHasUnique);
    CHECK(character.itemPackages.front().items.front().quantity == 99U);
}

TEST_CASE("Party loot failed native var writer cannot publish joined normal vars", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    const auto                       name = bahamut::map::BuildQuestCounterVarName(110001U, 0);
    PartyLootLuaFixture              fixture({}, "player:setCharVar('ordinary', 7)\nplayer:setCharVar(" + PartyLootQuoted(name) + ", 7)\n_G.PARTY_LOOT_SELECTED = player:getCharVar(" + PartyLootQuoted(name) + ")\nplayer:getQuest(110001):setCounter(0, 5)", true);
    PartyLootWarpDatabaseObservation database;
    database.failQuery = std::string(bahamut::map::kSaveCharacterVarSql);
    {
        bahamut::db::testing::ScopedDatabaseInstall scope(&database);
        REQUIRE_FALSE(fixture.Login().Succeeded());
    }
    CHECK(fixture.host.GetGlobalNumber("PARTY_LOOT_SELECTED") == 7.0);
    CHECK(PartyLootLiveVar(*fixture.Session().character, name) == 5);
    CHECK(PartyLootLiveVar(*fixture.Session().character, "ordinary") == 4);
    CHECK_FALSE(fixture.Session().genericVarsUnknown);
    CHECK(std::count(database.queries.begin(), database.queries.end(), "COMMIT") == 0);
    const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
    REQUIRE(saved.Succeeded());
    CHECK(PartyLootLiveVar(*saved.character, name) == 5);
    CHECK(PartyLootLiveVar(*saved.character, "ordinary") == 4);
}

TEST_CASE("Party loot known Warp frame refuses synchronous fenced callbacks for a peer", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    PartyLootLuaFixture fixture({}, "player:setCharVar('ordinary', 7)", true);
    auto                peer = MakePartyLootLuaCharacter();
    REQUIRE(fixture.runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ peer.CharacterId(), true }).Succeeded());
    const auto* prior = fixture.runtime.Sessions().GetSession(peer.CharacterId());
    REQUIRE(prior != nullptr);
    const auto                       peerMapGeneration   = prior->registrationGeneration;
    const auto                       peerWorldGeneration = prior->worldRegistrationGeneration;
    PartyLootWarpDatabaseObservation database;
    bool                             probed = false, refusedBegin = false, refusedEnd = false, refusedAirship = false;
    database.beforeQuery = [&](const std::string& query)
    {
        if (query != bahamut::map::kSetGenericCharacterVarSql || probed)
        {
            return;
        }
        probed                            = true;
        auto begin                        = bahamut::ipc::SessionBegin{ peer.CharacterId(), true };
        begin.worldRegistrationGeneration = peerWorldGeneration;
        refusedBegin                      = !fixture.runtime.ProcessSessionBegin(begin).Succeeded();
        auto end                          = bahamut::ipc::SessionEnd{ peer.CharacterId() };
        end.worldRegistrationGeneration   = peerWorldGeneration;
        refusedEnd                        = !fixture.runtime.ProcessSessionEnd(end).Succeeded();
        refusedAirship                    = fixture.runtime.Movement().EnsureAirshipRecovered(peer.CharacterId()).error ==
                                            bahamut::map::AirshipBookingError::ResyncRequired;
    };
    {
        bahamut::db::testing::ScopedDatabaseInstall scope(&database);
        REQUIRE(fixture.Login().Succeeded());
    }
    CHECK(probed);
    CHECK(refusedBegin);
    CHECK(refusedEnd);
    CHECK(refusedAirship);
    CHECK(std::count(database.queries.begin(), database.queries.end(), "START TRANSACTION") == 1);
    CHECK(std::count(database.queries.begin(), database.queries.end(), "COMMIT") == 1);
    const auto* current = fixture.runtime.Sessions().GetSession(peer.CharacterId());
    REQUIRE(current != nullptr);
    CHECK(current->registrationGeneration == peerMapGeneration);
    // The hold ends with this synchronous owner. Normal peer admission remains live.
    auto begin                        = bahamut::ipc::SessionBegin{ peer.CharacterId(), true };
    begin.worldRegistrationGeneration = peerWorldGeneration;
    REQUIRE(fixture.runtime.ProcessSessionBegin(begin).Succeeded());
}

TEST_CASE("Party loot joined broad clears preserve literal RAM wildcard behavior and receipts", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    for (const auto& prefix : { std::string("o"), std::string("%"), std::string("_") })
    {
        PartyLootLuaFixture fixture({}, "player:setCharVar('ordinary', 7)\nplayer:clearVarsWithPrefix(" + PartyLootQuoted(prefix) + ")", true);
        REQUIRE(fixture.Login().Succeeded());
        CHECK(PartyLootLiveVar(*fixture.Session().character, kPartyLootLuaMarker) == 1);
        const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
        REQUIRE(saved.Succeeded());
        CHECK(PartyLootLiveVar(*saved.character, kPartyLootLuaMarker) == 1);
        CHECK(PartyLootLiveVar(*saved.character, "ordinary") == 0);
        // SQL LIKE is broad; the established RAM clear uses the literal prefix.
        CHECK(PartyLootLiveVar(*fixture.Session().character, "ordinary") == (prefix == "o" ? 0 : 7));
    }
}

TEST_CASE("Party loot real Lua guarded query failure leaves normal and receipt vars intact", "[map][party-loot][lua][database][map-runtime-inventory]")
{
    PartyLootLuaFixture              fixture("player:setCharVar('ordinary', 7)");
    PartyLootWarpDatabaseObservation database;
    database.failQuery = std::string(bahamut::map::kLockGenericCharacterVarSql);
    {
        bahamut::db::testing::ScopedDatabaseInstall scope(&database);
        REQUIRE_FALSE(fixture.Login().Succeeded());
    }
    CHECK(PartyLootLiveVar(*fixture.Session().character, "ordinary") == 4);
    CHECK(PartyLootLiveVar(*fixture.Session().character, kPartyLootLuaMarker) == 1);
    CHECK_FALSE(fixture.Session().genericVarsUnknown);
    const auto saved = bahamut::map::LoadCharacterCore(fixture.character.CharacterId());
    REQUIRE(saved.Succeeded());
    CHECK(PartyLootLiveVar(*saved.character, "ordinary") == 4);
    CHECK(PartyLootLiveVar(*saved.character, kPartyLootLuaMarker) == 1);
}

TEST_CASE("Exact fishing and ammunition removal refuses a substituted instance", "[map][inventory][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character = MakeCharacter();
    auto normal    = std::find_if(character.itemPackages.begin(), character.itemPackages.end(), [](const auto& package)
                                  {
                                   return package.packageId == kCharacterItemPackageNormal;
                                  });
    REQUIRE(normal != character.itemPackages.end());
    normal->items = { { 9101, 6001, 2, 1 }, { 9102, 6001, 2, 1 } };
    InventoryOperation removal;
    removal.kind         = InventoryOperationKind::RemoveItemAtSlot;
    removal.packageId    = kCharacterItemPackageNormal;
    removal.itemId       = 6001;
    removal.quality      = 1;
    removal.quantity     = 1;
    removal.slot         = 0;
    removal.serverItemId = 9102;
    SECTION("same item in the selected slot cannot stand in for the captured instance")
    {
        InventoryOperation addition;
        addition.packageId          = kCharacterItemPackageNormal;
        addition.itemId             = 6002;
        addition.quantity           = 1;
        addition.quality            = 1;
        const std::array operations = { addition, removal };
        const auto       result     = ApplyInventoryOperations(character, character.id, operations);
        CHECK_FALSE(result.Succeeded());
        CHECK(result.clientSends.empty());
        const auto* unchanged = FindCharacterPackage(character, kCharacterItemPackageNormal);
        REQUIRE(unchanged);
        REQUIRE(unchanged->items.size() == 2);
        CHECK(unchanged->items[0].serverItemId == 9101);
        CHECK(unchanged->items[0].quantity == 2);
        CHECK(unchanged->items[1].serverItemId == 9102);
        CHECK(unchanged->items[1].quantity == 2);
    }
    SECTION("the captured instance is consumed exactly")
    {
        removal.slot      = 1;
        const auto result = ApplyInventoryOperations(character, character.id, std::span{ &removal, std::size_t{ 1 } });
        REQUIRE(result.Succeeded());
        REQUIRE(result.stateChanges.size() == 1);
        CHECK(result.stateChanges[0].item.serverItemId == 9102);
        CHECK(result.stateChanges[0].expectedQuantity == 2);
        CHECK(result.stateChanges[0].item.quantity == 1);
    }
    SECTION("normal slot-only removal retains its existing behavior")
    {
        removal.serverItemId = 0;
        const auto result    = ApplyInventoryOperations(character, character.id, std::span{ &removal, std::size_t{ 1 } });
        REQUIRE(result.Succeeded());
        CHECK(FindCharacterPackage(character, kCharacterItemPackageNormal)->items[0].quantity == 1);
    }
}

namespace
{

struct RodBaitFixture
{
    bahamut::test::TestApplication app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::TestPlayer      player{ app, 0x100 };
    // A second angler in the same runtime; the cast helpers act on `active`.
    std::optional<bahamut::test::TestPlayer> other;
    bahamut::test::TestPlayer*               active = &player;
    const std::uint32_t                      baitId;

    explicit RodBaitFixture(std::uint32_t itemId, std::vector<bahamut::test::TestQuestSpec> quests = {})
    : baitId(itemId)
    {
        RegisterAngler(0x100, "Aldric", std::move(quests), 9100);
        REQUIRE(player.Login().succeeded);
        app.Runtime().Inventory().SetGatheringDraw([]
                                                   {
                                                       return 0.99;
                                                   });
    }

    void AddPlayer(std::uint32_t sessionId, const std::string& name, std::vector<bahamut::test::TestQuestSpec> quests = {})
    {
        RegisterAngler(sessionId, name, std::move(quests), 9200);
        other.emplace(app, sessionId);
        REQUIRE(other->Login().succeeded);
    }

    // Replays the scripted draws in order, then falls back to 0.99.
    void ScriptDraws(std::vector<double> draws)
    {
        app.Runtime().Inventory().SetGatheringDraw([draws = std::move(draws), next = std::size_t{ 0 }]() mutable
                                                   {
                                                       return next < draws.size() ? draws[next++] : 0.99;
                                                   });
    }

    bahamut::map::MapSession& Session()
    {
        return *app.Runtime().Sessions().GetSession(active->SessionId());
    }

    // Gauge 10 selects depth 1, which the Bearded Rock pool has candidates for.
    static std::vector<std::uint8_t> Input(std::int32_t action, bool accepted = true, std::int32_t gauge = 10)
    {
        std::vector<std::uint8_t> tail;
        bahamut::protocol::game::support::AppendLuaInt32(tail, action);
        bahamut::protocol::game::support::AppendLuaInt32(tail, gauge);
        bahamut::protocol::game::support::AppendLuaBoolean(tail, accepted);
        bahamut::protocol::game::support::AppendLuaEnd(tail);
        return tail;
    }

    void Reply(const std::vector<std::uint8_t>& tail = { 0x0f })
    {
        const auto result = active->UpdateEvent(active->SessionId(), std::nullopt, tail);
        INFO(result.errorName);
        REQUIRE(result.succeeded);
    }

    void Begin(bool expectSession = true)
    {
        using namespace bahamut::map;
        Session().pendingFishingSource = MapSession::PendingGatheringSource{ active->SessionId(), gathering::kCommandFish };
        // The client echoes the pending source as the ninth operand of the commandJudgeMode kick.
        std::vector<std::uint8_t> kick;
        for (const std::int32_t value : { 0, 0, 0, 0, 0x4E26, 0 })
        {
            bahamut::protocol::game::support::AppendLuaInt32(kick, value);
        }
        bahamut::protocol::game::support::AppendLuaNil(kick);
        bahamut::protocol::game::support::AppendLuaInt32(kick, 0xF);
        bahamut::protocol::game::support::AppendLuaActor(kick, active->SessionId());
        for (int argument = 0; argument < 4; ++argument)
        {
            bahamut::protocol::game::support::AppendLuaNil(kick);
        }
        bahamut::protocol::game::support::AppendLuaEnd(kick);
        const auto result = active->StartEvent(active->SessionId(), "commandJudgeMode", 0, kStaticActorIdBase | gathering::kCommandFish, kick);
        INFO(result.errorName);
        REQUIRE(result.succeeded);
        Reply();
        if (!expectSession)
        {
            return;
        }
        REQUIRE(Session().activeFishingSession);
        Reply({ 0x03, 0x0f });
        Reply();
        Reply();
    }

    void AcceptDepth(std::int32_t gauge = 10)
    {
        Reply(Input(22711, true, gauge));
        REQUIRE(Session().activeFishingSession);
        REQUIRE(Session().activeFishingSession->CurrentToken().sequence == 2);
    }

    void RepeatDepth()
    {
        // Acknowledge the cast message before its one-second pause can elapse.
        Reply();
        REQUIRE(active->AdvanceEventTime(1.0).succeeded);
        Reply();
        Reply(Input(22711));
        Reply();
        REQUIRE(active->AdvanceEventTime(2.0).succeeded);
    }

    void CancelAfterWait()
    {
        // Acknowledge the wait result message, then the widget refresh.
        Reply();
        Reply();
        Reply(Input(22709));
        Reply();
        REQUIRE(active->AdvanceEventTime(1.0).succeeded);
        Reply();
    }

    // Casts at depth 2, where the first wait picks the last candidate and bites.
    void HookAtDepthTwo()
    {
        Begin();
        AcceptDepth(20);
        ScriptDraws({ 0.99, 0.0 });
        RepeatDepth();
        REQUIRE(Session().activeFishingSession);
        REQUIRE(Session().activeFishingSession->Phase() == bahamut::map::fishing::FishingPhase::Jig);
    }

    // Jigs on the sweet spot until the hooked fish is landed, then closes the event.
    void LandFish()
    {
        using namespace bahamut::map;
        // Acknowledge the bite message, then the widget refresh.
        Reply();
        Reply();
        for (int jig = 0; jig < fishing::kMaximumJigs && Session().activeFishingSession && Session().activeFishingSession->Phase() == fishing::FishingPhase::Jig; ++jig)
        {
            // Depth 2 fish sit at sweet spot -3, so the target angle is 20.
            Reply(Input(22708, true, 20));
            // Acknowledge the jig result message.
            Reply();
            if (Session().activeFishingSession && Session().activeFishingSession->Phase() == fishing::FishingPhase::Jig)
            {
                Reply();
            }
        }
        REQUIRE(Session().activeFishingSession);
        REQUIRE(Session().activeFishingSession->Phase() == fishing::FishingPhase::Caught);
        Reply();
        REQUIRE(active->AdvanceEventTime(1.0).succeeded);
        Reply();
        REQUIRE(Session().currentEventOwner == 0);
    }

    void RequireItemCount(std::uint32_t itemId, std::uint32_t expected)
    {
        using namespace bahamut::map;
        const auto count = [itemId](const CharacterCore& character)
        {
            const auto* package = ::FindCharacterItemPackage(character, kCharacterItemPackageNormal);
            REQUIRE(package);
            std::uint32_t quantity = 0;
            for (const auto& item : package->items)
            {
                if (item.itemId == itemId)
                {
                    quantity += item.quantity;
                }
            }
            return quantity;
        };
        INFO("item=" << itemId << " expected count=" << expected);
        REQUIRE(count(*Session().character) == expected);
        const auto saved = LoadCharacterCore(active->SessionId());
        REQUIRE(saved.Succeeded());
        REQUIRE(count(*saved.character) == expected);
    }

    void RequireCount(std::uint32_t expected)
    {
        RequireItemCount(baitId, expected);
    }

    // The quest row as seeded: phase, flags and counters survive a cast, live and saved.
    void RequireQuestHeld(const bahamut::test::TestQuestSpec& expected)
    {
        using namespace bahamut::map;
        const auto check = [&expected](const CharacterCore& character)
        {
            const auto quest = std::find_if(character.scenarioQuests.begin(), character.scenarioQuests.end(), [&expected](const CharacterScenarioQuest& row)
                                            {
                                                return row.questId == expected.questId;
                                            });
            REQUIRE(quest != character.scenarioQuests.end());
            CHECK(quest->currentPhase == expected.currentPhase);
            CHECK(quest->questFlags == expected.questFlags);
            CHECK(quest->counters == expected.counters);
        };
        check(*Session().character);
        const auto saved = LoadCharacterCore(active->SessionId());
        REQUIRE(saved.Succeeded());
        check(*saved.character);
    }

    using BagRow = std::tuple<std::uint64_t, std::uint32_t, std::uint32_t, std::uint8_t>;

    // The normal package as sorted (server id, item, quantity, quality) rows.
    static std::vector<BagRow> BagRows(const bahamut::map::CharacterCore& character)
    {
        const auto* package = ::FindCharacterItemPackage(character, bahamut::map::kCharacterItemPackageNormal);
        REQUIRE(package);
        std::vector<BagRow> rows;
        for (const auto& item : package->items)
        {
            rows.emplace_back(item.serverItemId, item.itemId, item.quantity, item.quality);
        }
        std::sort(rows.begin(), rows.end());
        return rows;
    }

    std::vector<BagRow> Bag()
    {
        return BagRows(*Session().character);
    }

    std::uint32_t FshExperience()
    {
        return Session().character->classExperience.GetExperienceForClassId(bahamut::ClassId::Fsh).value_or(0);
    }

    // The whole normal package and the Fsh EXP, live and saved.
    void RequireOutcome(const std::vector<BagRow>& bag, std::uint32_t experience)
    {
        using namespace bahamut::map;
        REQUIRE(Bag() == bag);
        REQUIRE(FshExperience() == experience);
        const auto saved = LoadCharacterCore(active->SessionId());
        REQUIRE(saved.Succeeded());
        REQUIRE(BagRows(*saved.character) == bag);
        REQUIRE(saved.character->classExperience.GetExperienceForClassId(bahamut::ClassId::Fsh).value_or(0) == experience);
    }

    void RequireQuestAbsent(std::uint32_t questId)
    {
        using namespace bahamut::map;
        const auto absent = [questId](const CharacterCore& character)
        {
            return std::none_of(character.scenarioQuests.begin(), character.scenarioQuests.end(), [questId](const CharacterScenarioQuest& row)
                                {
                                    return row.questId == questId;
                                });
        };
        REQUIRE(absent(*Session().character));
        const auto saved = LoadCharacterCore(active->SessionId());
        REQUIRE(saved.Succeeded());
        REQUIRE(absent(*saved.character));
    }

private:
    void RegisterAngler(std::uint32_t sessionId, const std::string& name, std::vector<bahamut::test::TestQuestSpec> quests, std::uint64_t firstItemId)
    {
        using namespace bahamut::map;
        bahamut::test::PlayerSpec spec;
        spec.sessionId      = sessionId;
        spec.name           = name;
        spec.zoneId         = 128;
        spec.position       = { 29.970, 45.830, -35.470, 0.0 };
        spec.mainSkill      = bahamut::ClassIdValue<std::uint8_t>(gathering::kClassFisher);
        spec.mainSkillLevel = 30;
        spec.quests         = std::move(quests);
        auto character      = bahamut::test::MakeTestCharacter(spec);
        character.playTime  = 1;
        auto* normal        = ::FindCharacterItemPackage(character, kCharacterItemPackageNormal);
        REQUIRE(normal);
        normal->items                     = { { firstItemId + 1, 7030001, 1, 1 }, { firstItemId + 2, baitId, 2, 1 } };
        character.activeEquipment.classId = gathering::kClassFisher;
        character.activeEquipment.entries = { { 0, firstItemId + 1, 7030001, 0 }, { 5, firstItemId + 2, baitId, 1 } };
        app.RegisterCharacter(std::move(character));
    }
};

} // namespace

TEST_CASE("Rod bait is debited once per accepted cast", "[map][fishing][inventory][lua][database][map-runtime-inventory]")
{
    RodBaitFixture fixture(3940001);
    for (std::uint32_t remaining : { 1U, 0U })
    {
        INFO("remaining after cast=" << remaining);
        fixture.Begin();
        fixture.RequireCount(remaining + 1);
        fixture.AcceptDepth();
        fixture.RequireCount(remaining);
        fixture.RepeatDepth();
        fixture.RequireCount(remaining);
        REQUIRE(fixture.Session().activeFishingSession);
        REQUIRE(fixture.Session().activeFishingSession->CurrentToken().sequence == 3);
        fixture.CancelAfterWait();
    }
    fixture.Begin(false);
    INFO("The next cast must refuse after the last bait was spent");
    REQUIRE_FALSE(fixture.Session().activeFishingSession);
    REQUIRE(fixture.Session().currentEventOwner == 0);
}

TEST_CASE("Rod bait debit lost save reply holds until reload applies the rows", "[map][fishing][inventory][lua][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    const bool applied = GENERATE(true, false);
    INFO("debit saved behind the lost reply: " << applied);
    RodBaitFixture fixture(3940001);
    fixture.Begin();
    fixture.RequireCount(2);

    const auto baitIn = [&fixture](const CharacterCore& character)
    {
        const auto* package = ::FindCharacterItemPackage(character, kCharacterItemPackageNormal);
        REQUIRE(package != nullptr);
        std::uint32_t quantity = 0;
        for (const auto& item : package->items)
        {
            quantity += item.itemId == fixture.baitId ? item.quantity : 0U;
        }
        return quantity;
    };
    const std::uint32_t debited = applied ? 1U : 2U;

    // The interface wraps the production database; its own anchor character is never used.
    bahamut::test::PlayerSpec anchor;
    anchor.sessionId = 0x102;
    anchor.name      = "Bait Interface Anchor";
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(bahamut::test::MakeTestCharacter(anchor));
    auto&                                                     db = dbInterface.db;
    db.onNextRealQuery(std::string(kUpdateServerItemQuantitySql), [&db, applied]
                       {
                           if (applied)
                           {
                               db.onNextCommit([]
                                               {
                                               },
                                               true);
                           }
                           else
                           {
                               db.onFailureOnce("COMMIT", 2013U);
                           }
                       });

    // The accepted depth debits the bait; its save reply is lost, or never reached the server.
    const auto lost = fixture.player.UpdateEvent(fixture.player.SessionId(), std::nullopt, RodBaitFixture::Input(22711));
    INFO(lost.errorName);
    CHECK_FALSE(fixture.Session().activeFishingSession);
    // The hold goes through the synthesis reload, which leaves the live event and its waits alone.
    CHECK(fixture.Session().synthesisReloadPending);
    CHECK(fixture.Session().airshipInventoryStatus == AirshipInventoryStatus::Current);
    CHECK(baitIn(*fixture.Session().character) == 2U);
    const auto held = LoadCharacterCore(fixture.player.SessionId());
    REQUIRE(held.Succeeded());
    CHECK(baitIn(*held.character) == debited);

    SECTION("a new cast during the hold is refused before it can debit anything")
    {
        const auto locksBefore = db.callsMatching(kLockCharacterRowSql).size();
        fixture.Begin(false);
        CHECK_FALSE(fixture.Session().activeFishingSession);
        CHECK(db.callsMatching(kLockCharacterRowSql).size() == locksBefore);
        CHECK(baitIn(*fixture.Session().character) == 2U);
        const auto refused = LoadCharacterCore(fixture.player.SessionId());
        REQUIRE(refused.Succeeded());
        CHECK(baitIn(*refused.character) == debited);
    }
    SECTION("reload leaves the live event and its parked wait")
    {
        // The script parked its closing wait after the refusal; reload must not discard it.
        const auto parkedId = [&fixture]() -> std::uint64_t
        {
            const MapSession& session = fixture.Session();
            for (const auto* wait : { &session.eventCoroutineWait, &session.backgroundCoroutineWait, &session.timedCoroutineWait })
            {
                if (wait->has_value())
                {
                    return (*wait)->coroutineId;
                }
            }
            return 0;
        };
        const auto owner = fixture.Session().currentEventOwner;
        const auto wait  = parkedId();
        REQUIRE(owner != 0);
        REQUIRE(wait != 0);
        fixture.player.TickEventCoroutines(0);
        CHECK(fixture.Session().currentEventOwner == owner);
        CHECK(parkedId() == wait);
        // The script still owns its cleanup: it must close the widget and end the event itself.
        for (int step = 0; step < 8 && fixture.Session().currentEventOwner != 0; ++step)
        {
            const auto& parked = fixture.Session().eventCoroutineWait;
            if (parked && parked->waitKind != MapCoroutineWaitKind::Time)
            {
                fixture.Reply();
            }
            else
            {
                REQUIRE(fixture.player.AdvanceEventTime(1.0).succeeded);
            }
        }
        CHECK(fixture.Session().currentEventOwner == 0);
    }

    fixture.player.TickEventCoroutines(0);
    CHECK_FALSE(fixture.Session().synthesisReloadPending);
    CHECK(fixture.Session().airshipInventoryStatus == AirshipInventoryStatus::Current);
    // The debit lands once when it saved and not at all when it rolled back.
    fixture.RequireCount(debited);
}

TEST_CASE("Rod lures are retained at accepted depth", "[map][fishing][inventory][lua][database][map-runtime-inventory]")
{
    RodBaitFixture fixture(3940101);
    fixture.Begin();
    fixture.AcceptDepth();
    fixture.RequireCount(2);
    fixture.RepeatDepth();
    fixture.RequireCount(2);
}

TEST_CASE("Rod depth refusal consumes no bait", "[map][fishing][inventory][lua][database][map-runtime-inventory]")
{
    RodBaitFixture fixture(3940001);
    fixture.Begin();
    SECTION("the depth widget refuses input")
    {
        fixture.Reply(RodBaitFixture::Input(22711, false));
    }
    SECTION("the native owner refuses a missing rod before accepting depth")
    {
        fixture.Session().character->activeEquipment.entries.clear();
        fixture.Reply(RodBaitFixture::Input(22711));
    }
    INFO("Refusal before accepted depth must leave bait untouched");
    fixture.RequireCount(2);
}

// To Fight a Fishback (110500) opens the Pixie Remora row of Bearded Rock at depth 2.
// The pick draws 0.99 and the first wait draws 0.0 to bite, so the last eligible row is hooked:
// the Remora when the gate is open, White Coral otherwise.
TEST_CASE("Rod fishing quest gate is per character", "[map][fishing][inventory][lua][database][map-runtime-inventory]")
{
    constexpr std::uint32_t kQuestId    = 110500;
    constexpr std::uint32_t kRemoraId   = 11000127;
    constexpr std::uint32_t kCoralId    = 10006108;
    constexpr std::uint32_t kHolderId   = 0x100;
    constexpr std::uint32_t kOutsiderId = 0x101;

    const bahamut::test::TestQuestSpec quest{ kQuestId, 1, 0x5, { 2, 5, 0, 1 } };
    RodBaitFixture                     fixture(3940001, { quest });
    fixture.AddPlayer(kOutsiderId, "Brynja");
    const bool holderFirst = GENERATE(true, false);
    INFO("quest holder casts first: " << holderFirst);

    bahamut::test::TestPlayer& holder   = fixture.player;
    bahamut::test::TestPlayer& outsider = *fixture.other;
    for (bahamut::test::TestPlayer* angler : holderFirst ? std::array{ &holder, &outsider } : std::array{ &outsider, &holder })
    {
        INFO("angler session=" << angler->SessionId());
        fixture.active = angler;
        fixture.HookAtDepthTwo();
        fixture.LandFish();
    }

    fixture.active = &holder;
    REQUIRE(fixture.Session().character->id == kHolderId);
    fixture.RequireItemCount(kRemoraId, 1);
    fixture.RequireItemCount(kCoralId, 0);
    fixture.RequireQuestHeld(quest);

    fixture.active = &outsider;
    REQUIRE(fixture.Session().character->id == kOutsiderId);
    fixture.RequireItemCount(kRemoraId, 0);
    fixture.RequireItemCount(kCoralId, 1);
    fixture.RequireQuestAbsent(kQuestId);
}

TEST_CASE("Cancelling a Fishback cast keeps the quest row, bait debit and quest state", "[map][fishing][inventory][lua][database][map-runtime-inventory]")
{
    constexpr std::uint32_t kQuestId  = 110500;
    constexpr std::uint32_t kRemoraId = 11000127;

    const bahamut::test::TestQuestSpec quest{ kQuestId, 1, 0x5, { 2, 5, 0, 1 } };
    RodBaitFixture                     fixture(3940001, { quest });
    const auto                         bagBefore        = fixture.Bag();
    const auto                         experienceBefore = fixture.FshExperience();
    // The accepted depth debits one bait; nothing else in the bag changes.
    auto       bagAfterCancel = bagBefore;
    const auto bait           = std::find_if(bagAfterCancel.begin(), bagAfterCancel.end(), [&fixture](const RodBaitFixture::BagRow& row)
                                             {
                                       return std::get<1>(row) == fixture.baitId;
                                             });
    REQUIRE(bait != bagAfterCancel.end());
    --std::get<2>(*bait);
    fixture.HookAtDepthTwo();
    const auto cancelledSessionId = fixture.Session().activeFishingSession->SessionId();
    fixture.RequireCount(1);

    fixture.CancelAfterWait();
    CHECK_FALSE(fixture.Session().activeFishingSession);
    REQUIRE(fixture.Session().currentEventOwner == 0);
    // The hooked Remora is not awarded: only the bait debit differs, EXP and the quest row are untouched.
    fixture.RequireOutcome(bagAfterCancel, experienceBefore);
    fixture.RequireQuestHeld(quest);

    // The next cast opens a fresh session whose first token is usable, and still reaches the Remora.
    fixture.Begin();
    fixture.AcceptDepth(20);
    CHECK(fixture.Session().activeFishingSession->SessionId() != cancelledSessionId);
    fixture.RequireCount(0);
    fixture.ScriptDraws({ 0.99, 0.0 });
    fixture.RepeatDepth();
    fixture.LandFish();
    fixture.RequireItemCount(kRemoraId, 1);
    fixture.RequireCount(0);
    // The native award writes the item and EXP, never the quest row.
    fixture.RequireQuestHeld(quest);
}

TEST_CASE("Guildleve inventory owner saves a stored quote once with history", "[map][inventory][guildleve][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto                       character = MakeCharacterWithItemPackage();
    CharacterRegionalGuildleve quote;
    quote.guildleveId = 12487;
    quote.slot        = 0;
    quote.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Completed);
    quote.attemptCount           = 2;
    quote.difficulty             = 1;
    quote.completionTime         = 1000;
    quote.aimTargets             = { 1, 0, 0, 0 };
    quote.aimCurrent             = quote.aimTargets;
    quote.rewardGil              = 50;
    quote.rewardExp              = 20;
    character.regionalGuildleves = { quote };
    for (auto& package : character.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageNormal)
        {
            package.items.push_back({ 8302, 12000042, 1, 0 });
            package.items.push_back({ 8303, 12000042, 5, 0 });
        }
    }
    for (auto& package : character.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageCurrencyCrystals)
        {
            package.items = { { 8301, 1000001, 100, 1 } };
        }
    }
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    const auto                                                id      = dbInterface.db.character().id;
    const auto                                                history = bahamut::db::PreparedStmt(std::string(kSavePublisherTerminalSql), id, quote.guildleveId, quote.completionTime, quote.completionTime, quote.completionTime, quote.attemptCount, quote.difficulty, std::uint8_t{ 2 }, quote.rewardGil, quote.rewardExp, false);
    REQUIRE(history);
    REQUIRE(history->RowsAffected() == 1);
    REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_quest_guildleve_item_acquisition (character_id,guildleve_id,attempt_count,battle_npc_id,aim_slot,item_id,item_instance_id,quantity) VALUES (?,?,?,?,?,?,?,?)",
                                      id,
                                      quote.guildleveId,
                                      quote.attemptCount,
                                      60823000U,
                                      std::uint8_t{ 0 },
                                      12000042U,
                                      std::uint64_t{ 8302 },
                                      1U));
    auto loaded = LoadSynthesisCharacterFenced(id);
    REQUIRE(loaded.Succeeded());
    const auto before       = *loaded.character;
    quote                   = before.regionalGuildleves.front();
    auto               copy = before;
    InventoryOperation grant;
    grant.packageId = kCharacterItemPackageCurrencyCrystals;
    grant.itemId    = 1000001;
    grant.quantity  = quote.rewardGil;
    grant.quality   = 1;
    std::vector<InventoryOperation> claimChanges;
    REQUIRE(BuildGuildleveAttemptItemRemovals(copy, quote.guildleveId, quote.attemptCount, claimChanges).Succeeded());
    claimChanges.push_back(grant);
    const auto plan = ApplyInventoryOperations(copy, id, claimChanges);
    REQUIRE(plan.Succeeded());
    std::vector<ItemChange> operations;
    for (const auto& change : plan.stateChanges)
    {
        REQUIRE((change.kind == ItemChangeKind::RemoveItem ||
                 change.kind == ItemChangeKind::UpdateItemSlot ||
                 change.kind == ItemChangeKind::UpdateItemQuantity));
        operations.push_back(change);
    }
    CharacterExperienceProgress progress{ id, before.classExperience, before.classLevels, false, before.restBonus, before.restBonusCheckpoint };
    REQUIRE(progress.experience.SetExperienceForClassId(before.parameters.mainSkill,
                                                        before.classExperience.GetExperienceForClassId(before.parameters.mainSkill).value() + quote.rewardExp));
    // `added` counts normal items a claim grants beside the removed attempt output.
    auto checkSaved = [&](bool claimed, std::size_t added = 0)
    {
        auto saved = LoadSynthesisCharacterFenced(id);
        REQUIRE(saved.Succeeded());
        REQUIRE(saved.character->regionalGuildleves.size() == 1);
        CHECK(saved.character->regionalGuildleves.front().rewardClaimed == claimed);
        CHECK(saved.character->classExperience.GetExperienceForClassId(before.parameters.mainSkill) ==
              before.classExperience.GetExperienceForClassId(before.parameters.mainSkill).value() + (claimed ? quote.rewardExp : 0));
        const auto* currency = FindCharacterPackage(*saved.character, kCharacterItemPackageCurrencyCrystals);
        REQUIRE(currency);
        REQUIRE(currency->items.size() == 1);
        CHECK(currency->items[0].serverItemId == 8301);
        CHECK(currency->items[0].quantity == 100 + (claimed ? quote.rewardGil : 0));
        const auto* normal = FindCharacterPackage(*saved.character, kCharacterItemPackageNormal);
        const auto* prior  = FindCharacterPackage(before, kCharacterItemPackageNormal);
        REQUIRE(normal);
        REQUIRE(prior);
        REQUIRE(normal->items.size() == prior->items.size() - (claimed ? 1 : 0) + added);
        CHECK(normal->items.front().serverItemId == prior->items.front().serverItemId);
        CHECK(normal->items.front().quantity == prior->items.front().quantity);
        const auto normalItem = std::find_if(normal->items.begin(), normal->items.end(), [](const auto& item)
                                             {
                                                 return item.serverItemId == 8303;
                                             });
        REQUIRE(normalItem != normal->items.end());
        CHECK(normalItem->quantity == 5);
        CHECK(std::any_of(normal->items.begin(), normal->items.end(), [](const auto& item)
                          {
                              return item.serverItemId == 8302;
                          }) == !claimed);
        auto outputReceipt = bahamut::db::PreparedStmt("SELECT consumed_at FROM chara_quest_guildleve_item_acquisition WHERE character_id=? AND item_instance_id=?", id, std::uint64_t{ 8302 });
        REQUIRE(outputReceipt);
        REQUIRE(outputReceipt->Next());
        CHECK(!outputReceipt->IsNull("consumed_at") == claimed);
        const auto receipt = bahamut::db::PreparedStmt(std::string(kReadPublisherTerminalSql), id, quote.guildleveId, quote.attemptCount);
        REQUIRE(receipt);
        REQUIRE(receipt->Next());
        CHECK(receipt->Get<bool>("claimed") == claimed);
        CHECK(receipt->Get<std::uint32_t>("reward_gil") == quote.rewardGil);
        CHECK(receipt->Get<std::uint32_t>("reward_exp") == quote.rewardExp);
        CHECK_FALSE(receipt->Next());
    };
    InventorySaveResult resultCode = InventorySaveResult::NotSaved;
    SECTION("a live checkpoint advance preserves the exact reward transaction")
    {
        auto advanced = before;
        ++advanced.restBonusCheckpoint;
        // A progress payload pending before admission must retain the newer live checkpoint.
        REQUIRE(SaveItemChangesWithGuildleveReward(advanced, quote, operations, progress, resultCode).Succeeded());
        CHECK(resultCode == InventorySaveResult::Saved);
        checkSaved(true);
        const auto saved = LoadSynthesisCharacterFenced(id);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->restBonus == before.restBonus);
        CHECK(saved.character->restBonusCheckpoint == advanced.restBonusCheckpoint);
    }
    SECTION("a stale checkpoint cannot regress saved rested EXP state")
    {
        REQUIRE(SaveRestedExperience(id, before.restBonus, before.restBonusCheckpoint + 1).Succeeded());
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode).Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
        checkSaved(false);
        const auto saved = LoadSynthesisCharacterFenced(id);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->restBonusCheckpoint == before.restBonusCheckpoint + 1);
    }
    SECTION("an overlapping claim loses at the saved claim fence")
    {
        bool overlapped         = false;
        bool duplicateSucceeded = true;
        dbInterface.db.onNextCommit([&]
                                    {
                                        overlapped = true;
                                        InventorySaveResult duplicateResultCode;
                                        duplicateSucceeded = SaveItemChangesWithGuildleveReward(before, quote, operations, progress, duplicateResultCode).Succeeded();
                                        CHECK(duplicateResultCode == InventorySaveResult::NotSaved);
                                    });
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode).Succeeded());
        CHECK(resultCode == InventorySaveResult::Saved);
        CHECK(overlapped);
        CHECK_FALSE(duplicateSucceeded);
        checkSaved(true);
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode).Succeeded());
        checkSaved(true);
    }
    SECTION("a failed history claim rolls gil experience and regional claim back together")
    {
        dbInterface.db.onFailureOnce(std::string(kClaimGuildleveHistorySql), 1);
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode).Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
        checkSaved(false);
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode).Succeeded());
        checkSaved(true);
    }
    const auto credits = [&]() -> std::int64_t
    {
        auto row = bahamut::db::PreparedStmt("SELECT credits FROM chara_faction_credits WHERE character_id=? AND faction_id=?", id, std::uint8_t{ 2 });
        REQUIRE(row);
        return row->Next() ? static_cast<std::int64_t>(row->Get<std::uint32_t>("credits")) : -1;
    };
    SECTION("a faction claim awards its credits with the claim and never twice")
    {
        const GuildleveFactionAward award{ 2, 10 };
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode, award).Succeeded());
        checkSaved(true);
        CHECK(credits() == 10);
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode, award).Succeeded());
        CHECK(credits() == 10);
    }
    SECTION("the claim grants the offer items in the same transaction")
    {
        InventoryOperation offer;
        offer.packageId                           = kCharacterItemPackageNormal;
        offer.itemId                              = 3020001;
        offer.quantity                            = 5;
        offer.quality                             = 1;
        offer.maxStack                            = 99;
        auto                            offerCopy = before;
        std::vector<InventoryOperation> offerChanges;
        REQUIRE(BuildGuildleveAttemptItemRemovals(offerCopy, quote.guildleveId, quote.attemptCount, offerChanges).Succeeded());
        offerChanges.push_back(grant);
        offerChanges.push_back(offer);
        const auto offerPlan = ApplyInventoryOperations(offerCopy, id, offerChanges);
        REQUIRE(offerPlan.Succeeded());
        // Changes that carry a grant the claim did not declare are refused.
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, offerPlan.stateChanges, progress, resultCode).Succeeded());
        checkSaved(false);
        const std::array<InventoryOperation, 1> grants{ offer };
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, offerPlan.stateChanges, progress, resultCode, {}, grants).Succeeded());
        checkSaved(true, 1);
        const auto saved = LoadSynthesisCharacterFenced(id);
        REQUIRE(saved.Succeeded());
        std::uint32_t granted = 0;
        for (const auto& package : saved.character->itemPackages)
        {
            for (const auto& item : package.items)
            {
                granted += package.packageId == kCharacterItemPackageNormal && item.itemId == 3020001 ? item.quantity : 0;
            }
        }
        CHECK(granted == 5);
    }
    SECTION("a claim without a faction award writes no credits")
    {
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode).Succeeded());
        CHECK(credits() == -1);
    }
    SECTION("a failed credit award rolls the whole claim back")
    {
        dbInterface.db.onFailureOnce(std::string(kAwardFactionCreditsSql), 1);
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode, GuildleveFactionAward{ 2, 10 }).Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
        checkSaved(false);
        CHECK(credits() == -1);
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode, GuildleveFactionAward{ 2, 10 }).Succeeded());
        checkSaved(true);
        CHECK(credits() == 10);
    }
    SECTION("a failed first-completion read aborts the claim and awards nothing")
    {
        dbInterface.db.onFailureOnce(std::string(kCountEarlierClaimedCompletionsSql), 1);
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode, GuildleveFactionAward{ 2, 10 }).Succeeded());
        CHECK(resultCode == InventorySaveResult::NotSaved);
        checkSaved(false);
        CHECK(credits() == -1);
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode, GuildleveFactionAward{ 2, 10 }).Succeeded());
        checkSaved(true);
        CHECK(credits() == 10);
    }
    SECTION("a leve claimed on an earlier attempt awards no credits again")
    {
        REQUIRE(bahamut::db::PreparedStmt(std::string(kSavePublisherTerminalSql), id, quote.guildleveId, quote.completionTime, quote.completionTime, quote.completionTime, std::uint16_t{ 1 }, quote.difficulty, std::uint8_t{ 2 }, quote.rewardGil, quote.rewardExp, true));
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode, GuildleveFactionAward{ 2, 10 }).Succeeded());
        checkSaved(true);
        CHECK(credits() == -1);
    }
    SECTION("an award stops at the credit cap")
    {
        REQUIRE(bahamut::db::PreparedStmt("INSERT INTO chara_faction_credits (character_id, faction_id, credits) VALUES (?, ?, ?)", id, std::uint8_t{ 2 }, std::uint16_t{ 9995 }));
        REQUIRE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode, GuildleveFactionAward{ 2, 10 }).Succeeded());
        CHECK(credits() == kFactionCreditCap);
    }
    SECTION("a lost save reply is resolved by the existing fenced load")
    {
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode).Succeeded());
        CHECK(resultCode == InventorySaveResult::Unknown);
        checkSaved(true);
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, quote, operations, progress, resultCode).Succeeded());
        checkSaved(true);
    }
    SECTION("completed quote and claimed state survive session admission")
    {
        MapSessionContainer sessions;
        const auto          zones = MakeZoneRegistry();
        REQUIRE(sessions.ApplySessionBegin({ id, true }, zones).Succeeded());
        const auto* session = sessions.GetSession(id);
        REQUIRE(session);
        REQUIRE(session->character);
        const auto relogged = *session->character;
        const auto pending  = relogged.regionalGuildleves.front();
        CHECK(pending.state == CharacterRegionalGuildleve::AttemptState::Completed);
        CHECK_FALSE(pending.rewardClaimed);
        REQUIRE(SaveItemChangesWithGuildleveReward(relogged, pending, operations, progress, resultCode).Succeeded());
        checkSaved(true);
        MapSessionContainer nextLogin;
        REQUIRE(nextLogin.ApplySessionBegin({ id, true }, zones).Succeeded());
        const auto& claimed = *nextLogin.GetSession(id)->character;
        CHECK(claimed.regionalGuildleves.front().rewardClaimed);
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(claimed, claimed.regionalGuildleves.front(), operations, progress, resultCode).Succeeded());
        checkSaved(true);
    }
    SECTION("a delayed previous attempt and a zero inherited quote cannot grant")
    {
        auto stale = quote;
        --stale.attemptCount;
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, stale, operations, progress, resultCode).Succeeded());
        stale           = quote;
        stale.rewardGil = 0;
        stale.rewardExp = 0;
        CHECK_FALSE(SaveItemChangesWithGuildleveReward(before, stale, {}, progress, resultCode).Succeeded());
        checkSaved(false);
    }
}

TEST_CASE("Guildleve roster items save exact output and progress once", "[map][inventory][guildleve][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character = MakeCharacterWithItemPackage();
    for (auto& package : character.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageNormal)
        {
            package.items = { { 9101, 12000042, 5, 0 } };
        }
    }
    CharacterRegionalGuildleve journal;
    journal.guildleveId = 10823;
    journal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Active);
    journal.attemptCount = 2;
    const auto now       = bahamut::db::PreparedStmt("SELECT UNIX_TIMESTAMP() AS now");
    REQUIRE(now);
    REQUIRE(now->Next());
    journal.startTime            = now->Get<std::uint32_t>("now");
    journal.aimTargets           = { 3, 0, 0, 0 };
    journal.rewardGil            = 50;
    journal.rewardExp            = 250;
    character.regionalGuildleves = { journal };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    const auto                                                id = dbInterface.db.character().id;
    GuildleveRosterItemRequest                                request;
    request.journal          = journal;
    request.battleNpcId      = 60823000;
    request.deadlineUtc      = journal.startTime + 1800;
    request.output.packageId = kCharacterItemPackageNormal;
    request.output.itemId    = 12000042;
    request.output.quantity  = 1;
    request.output.maxStack  = 99;
    SECTION("receipt failure rolls the isolated item and aim back")
    {
        dbInterface.db.onFailureOnce(std::string(kRecordGuildleveRosterItemSql), 0);
        const auto failed = AcquireGuildleveRosterItem(id, request);
        CHECK_FALSE(failed.Succeeded());
        auto saved = LoadSynthesisCharacterFenced(id);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->regionalGuildleves.front().aimCurrent[0] == 0);
        REQUIRE(FindCharacterPackage(*saved.character, kCharacterItemPackageNormal)->items.size() == 1);
        CHECK(FindCharacterPackage(*saved.character, kCharacterItemPackageNormal)->items.front().quantity == 5);
    }
    SECTION("lost save reply is replayed without another item or progress increment")
    {
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        const auto uncertain = AcquireGuildleveRosterItem(id, request);
        CHECK_FALSE(uncertain.Succeeded());
        CHECK(uncertain.resultCode == InventorySaveResult::Unknown);
        const auto replay = AcquireGuildleveRosterItem(id, request);
        REQUIRE(replay.Succeeded());
        std::vector<GuildleveAttemptItemReceipt> receipts;
        REQUIRE(ReadGuildleveAttemptItemsInCurrentTransaction(id, journal.guildleveId, journal.attemptCount, receipts).Succeeded());
        REQUIRE(receipts.size() == 1);
        CHECK(replay.savedProgressTimeUtc == receipts.front().acquiredAt);
        CHECK(replay.savedProgressTimeUtc >= journal.startTime);
        CHECK(replay.character->regionalGuildleves.front().aimCurrent[0] == 1);
        const auto* normal = FindCharacterPackage(*replay.character, kCharacterItemPackageNormal);
        REQUIRE(normal);
        REQUIRE(normal->items.size() == 2);
        CHECK(normal->items[0].serverItemId == 9101);
        CHECK(normal->items[0].quantity == 5);
        CHECK(normal->items[1].serverItemId != 9101);
        CHECK(normal->items[1].quantity == 1);
        auto stale = request;
        ++stale.journal.attemptCount;
        CHECK_FALSE(AcquireGuildleveRosterItem(id, stale).Succeeded());
    }
    SECTION("a receipt loads only the inventory slice of the character")
    {
        const auto before   = dbInterface.db.calls().size();
        const auto acquired = AcquireGuildleveRosterItem(id, request);
        REQUIRE(acquired.Succeeded());
        const auto issued = dbInterface.db.calls().size() - before;
        CHECK(issued <= 22);
        for (const auto sql : { kGetCharacterClassLevelsSql, kGetCharacterClassExperienceSql, kGetCharacterAppearanceSql, kGetCharacterVarsSql, kGetCharacterCommandsSql, kGetCharacterAetherytesSql, kGetCharacterCompletedQuestsSql })
        {
            CHECK(dbInterface.db.callsMatching(sql).empty());
        }
        CHECK(acquired.character->regionalGuildleves.front().aimCurrent[0] == 1);
    }
    SECTION("a hunt kill that yields several items advances the aim by that many")
    {
        request.output.quantity = 2;
        const auto acquired     = AcquireGuildleveRosterItem(id, request);
        REQUIRE(acquired.Succeeded());
        CHECK(acquired.character->regionalGuildleves.front().aimCurrent[0] == 2);
        const auto* normal = FindCharacterPackage(*acquired.character, kCharacterItemPackageNormal);
        REQUIRE(normal);
        REQUIRE(normal->items.size() == 2);
        CHECK(normal->items[1].quantity == 2);
        std::vector<GuildleveAttemptItemReceipt> receipts;
        REQUIRE(ReadGuildleveAttemptItemsInCurrentTransaction(id, journal.guildleveId, journal.attemptCount, receipts).Succeeded());
        REQUIRE(receipts.size() == 1);
        CHECK(receipts.front().quantity == 2);
    }
    SECTION("a quantity beyond the missing count saves nothing")
    {
        request.output.quantity = 4;
        CHECK_FALSE(AcquireGuildleveRosterItem(id, request).Succeeded());
        auto saved = LoadSynthesisCharacterFenced(id);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->regionalGuildleves.front().aimCurrent[0] == 0);
        CHECK(FindCharacterPackage(*saved.character, kCharacterItemPackageNormal)->items.size() == 1);
    }
    SECTION("admission fails an interrupted attempt and consumes only its exact output")
    {
        const auto acquired = AcquireGuildleveRosterItem(id, request);
        REQUIRE(acquired.Succeeded());
        const auto* normal = FindCharacterPackage(*acquired.character, kCharacterItemPackageNormal);
        REQUIRE(normal);
        REQUIRE(normal->items.size() == 2);
        const auto          outputId = normal->items[1].serverItemId;
        MapSessionContainer sessions;
        const auto          zones = MakeZoneRegistry();
        REQUIRE(sessions.ApplySessionBegin({ id, true }, zones).Succeeded());
        const auto& recovered = *sessions.GetSession(id)->character;
        CHECK(recovered.regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
        CHECK(recovered.regionalGuildleves.front().aimCurrent[0] == 1);
        const auto* remaining = FindCharacterPackage(recovered, kCharacterItemPackageNormal);
        REQUIRE(remaining);
        REQUIRE(remaining->items.size() == 1);
        CHECK(remaining->items.front().serverItemId == 9101);
        CHECK(remaining->items.front().quantity == 5);
        auto receipt = bahamut::db::PreparedStmt("SELECT item_instance_id,quantity,consumed_at FROM chara_quest_guildleve_item_acquisition WHERE character_id=?", id);
        REQUIRE(receipt);
        REQUIRE(receipt->Next());
        CHECK(receipt->Get<std::uint64_t>("item_instance_id") == outputId);
        CHECK(receipt->Get<std::uint32_t>("quantity") == 1);
        CHECK_FALSE(receipt->IsNull("consumed_at"));
        REQUIRE(CleanupGuildleveAttemptItems(id, 10823, 2).Succeeded());
    }
}

TEST_CASE("Guildleve ordered item stages keep exact output with their journal", "[map][inventory][guildleve][map-runtime-inventory]")
{
    using namespace bahamut::map;
    std::ifstream input("src/test/tests/data/guildleves/collect_10863.yaml");
    REQUIRE(input);
    const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    const auto        placement = data::guildleves::Decode(text);
    REQUIRE(placement.interactionSources);
    const auto& source = placement.interactionSources->front();
    const auto  item   = bahamut::db::PreparedStmt("SELECT max_stack,is_rare,is_exclusive FROM item WHERE item_id=?", source.itemId);
    REQUIRE(item);
    REQUIRE(item->Next());
    const auto clock = bahamut::db::PreparedStmt("SELECT UNIX_TIMESTAMP() AS now_utc,time_limit,aim_num1 FROM guildleve WHERE id=?", placement.guildleveId);
    REQUIRE(clock);
    REQUIRE(clock->Next());
    auto character = MakeCharacterWithItemPackage();
    for (auto& package : character.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageNormal)
        {
            package.items = { { 9101, source.itemId, source.quantity, 0 } };
        }
    }
    CharacterRegionalGuildleve journal;
    REQUIRE(placement.guildleveId == 10863);
    journal.guildleveId = static_cast<std::uint16_t>(placement.guildleveId);
    journal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Active);
    journal.attemptCount         = 2;
    journal.startTime            = clock->Get<std::uint32_t>("now_utc");
    journal.aimTargets           = { clock->Get<std::uint8_t>("aim_num1"), 0, 0, 0 };
    journal.rewardGil            = 100;
    journal.rewardExp            = 500;
    character.regionalGuildleves = { journal };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    const auto                                                id = dbInterface.db.character().id;
    GuildleveCollectionStageRequest                           request;
    request.journal     = journal;
    request.stageIndex  = 0;
    request.deadlineUtc = journal.startTime + clock->Get<std::uint32_t>("time_limit") * 60U;
    for (const auto& stage : *placement.interactionSources)
    {
        request.stageAimSlots.push_back(stage.aimSlot);
        InventoryOperation output;
        output.packageId   = kCharacterItemPackageNormal;
        output.itemId      = stage.itemId;
        output.quantity    = stage.quantity;
        output.maxStack    = item->Get<std::uint32_t>("max_stack");
        output.isRare      = item->Get<bool>("is_rare");
        output.isExclusive = item->Get<bool>("is_exclusive");
        request.stageOutputs.push_back(output);
    }
    SECTION("receipt failure rolls back output and ordered aim together")
    {
        dbInterface.db.onFailureOnce(std::string(kInsertGuildleveEvidenceSql), 0);
        const auto failed = AcquireGuildleveCollectionStage(id, request);
        CHECK_FALSE(failed.items.Succeeded());
        const auto saved = LoadSynthesisCharacterFenced(id);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->regionalGuildleves.front().aimCurrent[0] == 0);
        const auto* normal = FindCharacterPackage(*saved.character, kCharacterItemPackageNormal);
        REQUIRE(normal);
        REQUIRE(normal->items.size() == 1);
        CHECK(normal->items.front().serverItemId == 9101);
    }
    SECTION("a lost save reply and duplicate stage produce one exact item")
    {
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        const auto uncertain = AcquireGuildleveCollectionStage(id, request);
        CHECK(uncertain.items.resultCode == InventorySaveResult::Unknown);
        const auto replay = AcquireGuildleveCollectionStage(id, request);
        REQUIRE(replay.items.Succeeded());
        CHECK(replay.progress.stageCount == 1);
        CHECK(replay.progress.journal.aimCurrent[0] == 1);
        std::vector<GuildleveInteractionItemReceipt> outputs;
        REQUIRE(ReadGuildleveInteractionItemsInCurrentTransaction(id, journal.guildleveId, journal.attemptCount, outputs).Succeeded());
        REQUIRE(outputs.size() == 1);
        CHECK(outputs.front().itemInstanceId != 9101);
        CHECK(outputs.front().itemId == source.itemId);
        CHECK(outputs.front().quantity == source.quantity);
        const auto* normal = FindCharacterPackage(*replay.items.character, kCharacterItemPackageNormal);
        REQUIRE(normal);
        REQUIRE(normal->items.size() == 2);
        CHECK(normal->items.front().serverItemId == 9101);
        CHECK(normal->items.front().quantity == source.quantity);
        auto skipped       = request;
        skipped.stageIndex = 2;
        CHECK_FALSE(AcquireGuildleveCollectionStage(id, skipped).items.Succeeded());
    }
    SECTION("admission failure consumes only its stage-owned instance")
    {
        const auto acquired = AcquireGuildleveCollectionStage(id, request);
        REQUIRE(acquired.items.Succeeded());
        MapSessionContainer sessions;
        const auto          zones = MakeZoneRegistry();
        REQUIRE(sessions.ApplySessionBegin({ id, true }, zones).Succeeded());
        const auto& recovered = *sessions.GetSession(id)->character;
        CHECK(recovered.regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
        const auto* normal = FindCharacterPackage(recovered, kCharacterItemPackageNormal);
        REQUIRE(normal);
        REQUIRE(normal->items.size() == 1);
        CHECK(normal->items.front().serverItemId == 9101);
        std::vector<GuildleveInteractionItemReceipt> outputs;
        REQUIRE(ReadGuildleveInteractionItemsInCurrentTransaction(id, journal.guildleveId, journal.attemptCount, outputs).Succeeded());
        REQUIRE(outputs.size() == 1);
        CHECK(outputs.front().consumed);
        REQUIRE(CleanupGuildleveAttemptItems(id, journal.guildleveId, journal.attemptCount).Succeeded());
    }
}

TEST_CASE("Guildleve mixed clear waits for its exact item receipt and saves once", "[map][inventory][guildleve][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto character = MakeCharacterWithItemPackage();
    for (auto& package : character.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageNormal)
        {
            package.items = { { 9201, 12000101, 5, 0 } };
        }
    }
    CharacterRegionalGuildleve journal;
    journal.guildleveId = 10868;
    journal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Active);
    journal.attemptCount = 2;
    const auto now       = bahamut::db::PreparedStmt("SELECT UNIX_TIMESTAMP() AS now");
    REQUIRE(now);
    REQUIRE(now->Next());
    journal.startTime            = now->Get<std::uint32_t>("now");
    journal.aimTargets           = { 2, 0, 0, 0 };
    journal.rewardGil            = 100;
    journal.rewardExp            = 500;
    character.regionalGuildleves = { journal };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    const auto                                                id = dbInterface.db.character().id;
    GuildleveRosterClearRequest                               clear;
    clear.journal                 = journal;
    clear.battleNpcId             = 60868001;
    clear.requiredItemBattleNpcId = 60868000;
    clear.requiredItemId          = 12000101;
    clear.deadlineUtc             = journal.startTime + 1800;
    clear.observedTimeUtc         = journal.startTime;
    CHECK_FALSE(AdvanceGuildleveRosterClear(id, clear).Succeeded());
    auto saved = LoadSynthesisCharacterFenced(id);
    REQUIRE(saved.Succeeded());
    CHECK(saved.character->regionalGuildleves.front().aimCurrent[0] == 0);
    REQUIRE(FindCharacterPackage(*saved.character, kCharacterItemPackageNormal)->items.size() == 1);
    GuildleveRosterItemRequest item;
    item.journal          = journal;
    item.battleNpcId      = 60868000;
    item.deadlineUtc      = clear.deadlineUtc;
    item.output.packageId = kCharacterItemPackageNormal;
    item.output.itemId    = 12000101;
    item.output.quantity  = 1;
    item.output.maxStack  = 99;
    const auto acquired   = AcquireGuildleveRosterItem(id, item);
    REQUIRE(acquired.Succeeded());
    clear.journal = acquired.character->regionalGuildleves.front();
    REQUIRE(clear.journal.aimCurrent[0] == 1);
    SECTION("clear UPDATE failure preserves the saved first output")
    {
        dbInterface.db.onFailureOnce(std::string(kAdvanceGuildleveMixedClearSql), 0);
        CHECK_FALSE(AdvanceGuildleveRosterClear(id, clear).Succeeded());
        saved = LoadSynthesisCharacterFenced(id);
        REQUIRE(saved.Succeeded());
        CHECK(saved.character->regionalGuildleves.front().aimCurrent[0] == 1);
        REQUIRE(FindCharacterPackage(*saved.character, kCharacterItemPackageNormal)->items.size() == 2);
    }
    SECTION("lost clear save reply replays without another aim or output")
    {
        dbInterface.db.onNextCommit([]
                                    {
                                    },
                                    true);
        const auto uncertain = AdvanceGuildleveRosterClear(id, clear);
        CHECK_FALSE(uncertain.Succeeded());
        CHECK(uncertain.resultCode == InventorySaveResult::Unknown);
        CHECK(uncertain.savedProgressTimeUtc == 0);
    }
    const auto completed = AdvanceGuildleveRosterClear(id, clear);
    REQUIRE(completed.Succeeded());
    CHECK(completed.savedProgressTimeUtc == std::max(clear.observedTimeUtc, acquired.savedProgressTimeUtc));
    CHECK(completed.character->regionalGuildleves.front().aimCurrent[0] == 2);
    const auto replay = AdvanceGuildleveRosterClear(id, clear);
    REQUIRE(replay.Succeeded());
    CHECK(replay.savedProgressTimeUtc == std::max(clear.observedTimeUtc, acquired.savedProgressTimeUtc));
    CHECK(replay.character->regionalGuildleves.front().aimCurrent[0] == 2);
    const auto* normal = FindCharacterPackage(*replay.character, kCharacterItemPackageNormal);
    REQUIRE(normal);
    REQUIRE(normal->items.size() == 2);
    CHECK(normal->items[0].serverItemId == 9201);
    CHECK(normal->items[0].quantity == 5);
    CHECK(normal->items[1].serverItemId != 9201);
    CHECK(normal->items[1].itemId == 12000101);
    CHECK(normal->items[1].quantity == 1);
    const auto receipts = bahamut::db::PreparedStmt("SELECT COUNT(*) AS count FROM chara_quest_guildleve_item_acquisition WHERE character_id=?", id);
    REQUIRE(receipts);
    REQUIRE(receipts->Next());
    CHECK(receipts->Get<std::uint32_t>("count") == 1);
    auto expired            = clear;
    expired.observedTimeUtc = clear.deadlineUtc + 1;
    CHECK_FALSE(AdvanceGuildleveRosterClear(id, expired).Succeeded());
    auto stale = clear;
    ++stale.journal.attemptCount;
    CHECK_FALSE(AdvanceGuildleveRosterClear(id, stale).Succeeded());
}

TEST_CASE("Guildleve mixed clear advances one aim per clear NPC across a four-NPC roster", "[map][inventory][guildleve][map-runtime-inventory]")
{
    using namespace bahamut::map;
    auto                       character = MakeCharacterWithItemPackage();
    CharacterRegionalGuildleve journal;
    journal.guildleveId = 12468;
    journal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Active);
    journal.attemptCount = 1;
    const auto now       = bahamut::db::PreparedStmt("SELECT UNIX_TIMESTAMP() AS now");
    REQUIRE(now);
    REQUIRE(now->Next());
    journal.startTime            = now->Get<std::uint32_t>("now");
    journal.aimTargets           = { 4, 0, 0, 0 };
    journal.rewardGil            = 140;
    journal.rewardExp            = 900;
    character.regionalGuildleves = { journal };
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
    const auto                                                id = dbInterface.db.character().id;
    GuildleveRosterClearRequest                               clear;
    clear.journal                 = journal;
    clear.battleNpcId             = 62468001;
    clear.requiredItemBattleNpcId = 62468000;
    clear.requiredItemId          = 12000101;
    clear.deadlineUtc             = journal.startTime + 1800;
    clear.observedTimeUtc         = journal.startTime;
    // No item is held yet, so a clear-only kill saves nothing.
    CHECK_FALSE(AdvanceGuildleveRosterClear(id, clear).Succeeded());
    GuildleveRosterItemRequest item;
    item.journal          = journal;
    item.battleNpcId      = 62468000;
    item.deadlineUtc      = clear.deadlineUtc;
    item.output.packageId = kCharacterItemPackageNormal;
    item.output.itemId    = 12000101;
    item.output.quantity  = 1;
    item.output.maxStack  = 99;
    const auto acquired   = AcquireGuildleveRosterItem(id, item);
    REQUIRE(acquired.Succeeded());
    CHECK(acquired.character->regionalGuildleves.front().aimCurrent[0] == 1);
    clear.journal     = acquired.character->regionalGuildleves.front();
    const auto second = AdvanceGuildleveRosterClear(id, clear);
    REQUIRE(second.Succeeded());
    CHECK(second.character->regionalGuildleves.front().aimCurrent[0] == 2);
    // A retry from the pre-save journal replays without another aim.
    const auto replay = AdvanceGuildleveRosterClear(id, clear);
    REQUIRE(replay.Succeeded());
    CHECK(replay.character->regionalGuildleves.front().aimCurrent[0] == 2);
    clear.journal     = second.character->regionalGuildleves.front();
    clear.battleNpcId = 62468002;
    const auto third  = AdvanceGuildleveRosterClear(id, clear);
    REQUIRE(third.Succeeded());
    CHECK(third.character->regionalGuildleves.front().aimCurrent[0] == 3);
    clear.journal     = third.character->regionalGuildleves.front();
    clear.battleNpcId = 62468003;
    const auto fourth = AdvanceGuildleveRosterClear(id, clear);
    REQUIRE(fourth.Succeeded());
    CHECK(fourth.character->regionalGuildleves.front().aimCurrent[0] == 4);
    const auto receipts = bahamut::db::PreparedStmt("SELECT COUNT(*) AS count FROM chara_quest_guildleve_item_acquisition WHERE character_id=?", id);
    REQUIRE(receipts);
    REQUIRE(receipts->Next());
    CHECK(receipts->Get<std::uint32_t>("count") == 1);
    // A journal at its target admits no further clear.
    clear.journal = fourth.character->regionalGuildleves.front();
    CHECK_FALSE(AdvanceGuildleveRosterClear(id, clear).Succeeded());
}

TEST_CASE("Fieldcraft steps keep item EXP and aim in one receipt", "[map][inventory][guildleve][database][map-runtime-inventory]")
{
    using namespace bahamut::map;
    for (const bool acquisition : { true, false })
    {
        CAPTURE(acquisition);
        const std::uint16_t guildleveId = acquisition ? 3200 : 3201;
        std::ifstream       input("data/guildleves/lower_la_noscea/" + std::to_string(guildleveId) + ".yaml");
        REQUIRE(input);
        const std::string text((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        const auto        placement = data::guildleves::Decode(text);
        REQUIRE(placement.gatheringSources);
        REQUIRE(placement.gatheringSources->size() == 1);
        const auto& source  = placement.gatheringSources->front();
        const auto  catalog = LoadActivityCatalogs();
        INFO(catalog.message);
        REQUIRE(catalog.Succeeded());
        const auto* point = catalog.gathering->PointById(source.catalogPointId);
        REQUIRE(point);
        const auto entries = catalog.gathering->EntriesForPool(point->itemPoolId);
        REQUIRE_FALSE(entries.empty());
        const auto row = bahamut::db::PreparedStmt(
            "SELECT UNIX_TIMESTAMP() AS now_utc,time_limit,aim_num1,aim_num2,aim_num3,aim_num4,item1 FROM guildleve WHERE id=?", guildleveId);
        REQUIRE(row);
        REQUIRE(row->Next());
        const auto itemId              = acquisition ? row->Get<std::uint32_t>("item1") : entries.front().itemId;
        auto       character           = MakeCharacterWithItemPackage();
        character.parameters.mainSkill = gathering::kClassMiner;
        REQUIRE(character.classLevels.SetLevelForClassId(bahamut::ClassId::Min, 1));
        REQUIRE(character.classExperience.SetExperienceForClassId(bahamut::ClassId::Min, 100));
        for (auto& package : character.itemPackages)
        {
            if (package.packageId == kCharacterItemPackageNormal)
            {
                package.items = { { 9101, itemId, 5, 1 } };
            }
        }
        CharacterRegionalGuildleve journal;
        journal.guildleveId = guildleveId;
        journal.SetAttemptState(CharacterRegionalGuildleve::AttemptState::Active);
        journal.attemptCount         = 1;
        journal.startTime            = row->Get<std::uint32_t>("now_utc");
        journal.aimTargets           = { row->Get<std::uint8_t>("aim_num1"), row->Get<std::uint8_t>("aim_num2"), row->Get<std::uint8_t>("aim_num3"), row->Get<std::uint8_t>("aim_num4") };
        journal.rewardGil            = 100;
        journal.rewardExp            = 500;
        character.regionalGuildleves = { journal };
        bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(std::move(character));
        const auto                                                id     = dbInterface.db.character().id;
        const auto                                                loaded = LoadSynthesisCharacterFenced(id);
        REQUIRE(loaded.Succeeded());
        auto               copy = *loaded.character;
        InventoryOperation output;
        output.packageId       = kCharacterItemPackageNormal;
        output.itemId          = itemId;
        output.quantity        = 1;
        output.quality         = 1;
        output.maxStack        = 99;
        output.isolateInstance = acquisition;
        const auto plan        = ApplyInventoryOperations(copy, id, std::span<const InventoryOperation>(&output, 1));
        REQUIRE(plan.Succeeded());
        std::vector<ItemChange> operations;
        for (const auto& change : plan.stateChanges)
        {
            REQUIRE((change.kind == ItemChangeKind::AddItem || change.kind == ItemChangeKind::UpdateItemQuantity));
            operations.push_back(change);
        }
        CharacterExperienceProgress progress{ id, loaded.character->classExperience, loaded.character->classLevels, false, loaded.character->restBonus, loaded.character->restBonusCheckpoint };
        REQUIRE(progress.experience.SetExperienceForClassId(bahamut::ClassId::Min, 101));
        GuildleveGatherActionUpdate captured;
        captured.journal               = journal;
        captured.deadlineUtc           = journal.startTime + row->Get<std::uint32_t>("time_limit") * 60U;
        captured.action                = { 1, 1, 0xD0000100U, source.catalogPointId, source.aimSlot, acquisition, itemId, 1, 1, 0, journal.startTime, false };
        auto                update     = captured;
        InventorySaveResult resultCode = InventorySaveResult::NotSaved;
        const auto          saveAward  = [&](GuildleveGatherActionUpdate& award)
        {
            const CharacterTransactionResult saved = SaveGuildleveGatherAward(id, operations, progress, award);
            resultCode                             = saved.outcome;
            return saved.save;
        };
        SECTION("receipt failure rolls back all three owners")
        {
            dbInterface.db.onFailureOnce(std::string(kInsertGuildleveGatherActionSql), 0);
            CHECK_FALSE(saveAward(update).Succeeded());
            CHECK(resultCode == InventorySaveResult::NotSaved);
            const auto absent = ResolveGuildleveGatherAction(id, captured);
            REQUIRE(absent.save.Succeeded());
            CHECK_FALSE(absent.found);
            const auto saved = LoadSynthesisCharacterFenced(id);
            REQUIRE(saved.Succeeded());
            CHECK(saved.character->regionalGuildleves.front().aimCurrent[source.aimSlot] == 0);
            CHECK(saved.character->classExperience.GetExperienceForClassId(bahamut::ClassId::Min) == 100);
            REQUIRE(FindCharacterPackage(*saved.character, kCharacterItemPackageNormal)->items.size() == 1);
            CHECK(FindCharacterPackage(*saved.character, kCharacterItemPackageNormal)->items.front().quantity == 5);
        }
        SECTION("lost save reply is applied and replayed without more item or EXP")
        {
            dbInterface.db.onNextCommit([]
                                        {
                                        },
                                        true);
            CHECK_FALSE(saveAward(update).Succeeded());
            CHECK(resultCode == InventorySaveResult::Unknown);
            const auto applied = ResolveGuildleveGatherAction(id, captured);
            REQUIRE(applied.save.Succeeded());
            REQUIRE(applied.found);
            CHECK(applied.finalProgressTimeUtc == journal.startTime);
            CHECK(applied.character->regionalGuildleves.front().aimCurrent[source.aimSlot] == 1);
            CHECK(applied.character->classExperience.GetExperienceForClassId(bahamut::ClassId::Min) == 101);
            auto replay = captured;
            REQUIRE(saveAward(replay).Succeeded());
            CHECK(replay.replayed);
            const auto saved = ResolveGuildleveGatherAction(id, captured);
            REQUIRE(saved.found);
            CHECK(saved.character->classExperience.GetExperienceForClassId(bahamut::ClassId::Min) == 101);
            const auto* normal = FindCharacterPackage(*saved.character, kCharacterItemPackageNormal);
            REQUIRE(normal);
            CHECK(normal->items.size() == (acquisition ? 2 : 1));
            CHECK(normal->items.front().serverItemId == 9101);
            CHECK(normal->items.front().quantity == (acquisition ? 5U : 6U));
            auto stale = captured;
            ++stale.action.sourceActorId;
            CHECK_FALSE(ResolveGuildleveGatherAction(id, stale).save.Succeeded());
            ++stale.journal.attemptCount;
            CHECK_FALSE(saveAward(stale).Succeeded());
            MapSessionContainer sessions;
            REQUIRE(sessions.ApplySessionBegin({ id, true }, MakeZoneRegistry()).Succeeded());
            const auto& recovered = *sessions.GetSession(id)->character;
            CHECK(recovered.regionalGuildleves.front().state == CharacterRegionalGuildleve::AttemptState::Failed);
            const auto* remaining = FindCharacterPackage(recovered, kCharacterItemPackageNormal);
            REQUIRE(remaining);
            REQUIRE(remaining->items.size() == 1);
            CHECK(remaining->items.front().serverItemId == 9101);
            CHECK(remaining->items.front().quantity == (acquisition ? 5U : 6U));
            std::vector<GuildleveGatherAction> receipts;
            REQUIRE(ReadGuildleveGatherActionsInCurrentTransaction(id, guildleveId, journal.attemptCount, receipts).Succeeded());
            REQUIRE(receipts.size() == 1);
            CHECK(receipts.front().consumed == acquisition);
            CHECK((receipts.front().itemInstanceId != 0) == acquisition);
            REQUIRE(CleanupGuildleveAttemptItems(id, guildleveId, journal.attemptCount).Succeeded());
        }
    }
}
