// Parse the wire enum before Windows headers can remap SendMessage.
#include "protocol/opcodes.h"

#include "harness/test_application.h"
#include "harness/test_game_messages.h"
#include "harness/test_player.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"

#include "actor/static_actors.h"
#include "common/db/fake_database.h"
#include "harness/character_interface_database.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "map/map_runtime_social.h"
#include "map_static_data.h"
#include "protocol/game/support/lua_params.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#ifdef SendMessage
#undef SendMessage
#endif

namespace
{

using namespace bahamut::map;
namespace fixtures = bahamut::test::map_lua_runtime;
using bahamut::protocol::MapServerOpcode;
using bahamut::test::TestApplication;
using bahamut::test::TestPlayer;

constexpr std::uint32_t kSessionId       = 0x100;
constexpr std::uint32_t kSkinItemId      = 10007005U;
constexpr std::uint16_t kYouUnableObtain = 25060U;

CharacterItemPackage& LootPackage(CharacterCore& core)
{
    auto* package = FindCharacterItemPackage(core, kCharacterItemPackageLoot);
    if (package == nullptr)
    {
        CharacterItemPackage created;
        created.packageId = kCharacterItemPackageLoot;
        core.itemPackages.push_back(std::move(created));
        package = FindCharacterItemPackage(core, kCharacterItemPackageLoot);
    }
    REQUIRE(package != nullptr);
    return *package;
}

std::size_t LootCount(const CharacterCore& core)
{
    const auto* package = FindCharacterItemPackage(core, kCharacterItemPackageLoot);
    return package == nullptr ? 0U : package->items.size();
}

} // namespace

TEST_CASE("zone-in empties the loot list and reports each lost item", "[map][loot][inventory][database][loot-list]")
{
    TestApplication           app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::PlayerSpec spec;
    spec.sessionId     = kSessionId;
    spec.name          = "Loot List Fixture";
    CharacterCore core = bahamut::test::MakeTestCharacter(spec);
    LootPackage(core).items.push_back(fixtures::MakeInventoryItem(0U, kSkinItemId, 1U));
    app.RegisterCharacter(std::move(core));

    TestPlayer player(app, kSessionId);
    const auto login = player.Login();
    INFO(login.errorName);
    REQUIRE(login.succeeded);
    const auto* session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    REQUIRE(LootCount(*session->character) == 1U);

    const auto packet = BuildZoneInCompletePacket(kSessionId, 0U, 0U);
    REQUIRE(packet.has_value());
    REQUIRE(fixtures::ProcessClientSubPacket(app.Runtime(), *packet).Succeeded());

    session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    CHECK(LootCount(*session->character) == 0U);
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    CHECK(LootCount(*loaded.character) == 0U);
    CHECK(bahamut::test::CountGameMessages(app.Runtime().ProcessDrainPendingSends(kSessionId).clientSends, kYouUnableObtain) == 1U);
    CHECK(app.Runtime().PendingLootListCount() == 0U);
}

namespace
{

namespace support = bahamut::protocol::game::support;

constexpr std::uint32_t kRecipientSessionId = 0x101;
constexpr std::uint32_t kTransferCommand    = 24225U;
constexpr std::uint64_t kTransferGroupId    = 0x8000000000000601ULL;

// Seeds the database interface only; it takes no part in a case.
constexpr std::uint32_t kInterfaceSessionId = 0x102;

// The fixture coffer template releases these two items, in this order.
// src/test/tests/fixtures/lua/loot_list_coffer/actor_templates/object/LootListCoffer.lua
constexpr std::uint32_t kFirstCofferItem  = kSkinItemId;
constexpr std::uint32_t kSecondCofferItem = 1000004U;

// The rare coffer template releases a catalog item flagged Rare in the shipped item table
// (a scripts-root fixture loads its own catalog, so the flag cannot be patched in memory).
// src/test/tests/fixtures/lua/loot_list_coffer/actor_templates/object/LootListRareCoffer.lua
constexpr std::uint32_t kRareCofferItem = 4030013U;

// The coffer stands in a starter content area, the kind a seeded roster can own.
constexpr std::uint32_t    kCofferZoneId   = 184U;
constexpr std::string_view kCofferAreaName = "SimpleContent30079";
constexpr std::uint32_t    kCofferAreaType = 1U;
constexpr std::uint64_t    kPastHoldMillis = 3U * 60U * 1000U;

std::uint64_t NowMillis()
{
    return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}

CharacterCore MakeLootHolder(std::uint32_t sessionId, const char* name, std::size_t fillerCount, std::uint32_t fillerItemId)
{
    bahamut::test::PlayerSpec spec;
    spec.sessionId     = sessionId;
    spec.name          = name;
    CharacterCore core = bahamut::test::MakeTestCharacter(spec);
    auto&         loot = LootPackage(core);
    for (std::size_t i = 0U; i < fillerCount; ++i)
    {
        loot.items.push_back(fixtures::MakeInventoryItem(0U, fillerItemId, 1U));
    }
    return core;
}

std::vector<CharacterInventoryItem> SavedLoot(std::uint32_t characterId)
{
    const auto loaded = LoadCharacterCore(characterId);
    REQUIRE(loaded.Succeeded());
    const auto* loot = FindCharacterItemPackage(*loaded.character, kCharacterItemPackageLoot);
    return loot == nullptr ? std::vector<CharacterInventoryItem>{} : loot->items;
}

std::vector<CharacterInventoryItem> LiveLoot(TestApplication& app, std::uint32_t sessionId)
{
    const auto* session = app.Runtime().Sessions().GetSession(sessionId);
    REQUIRE((session && session->character));
    const auto* loot = FindCharacterItemPackage(*session->character, kCharacterItemPackageLoot);
    return loot == nullptr ? std::vector<CharacterInventoryItem>{} : loot->items;
}

// What the character holds in every package but the loot list.
std::uint32_t HeldOutsideLoot(const CharacterCore& core, std::uint32_t itemId)
{
    std::uint32_t held = 0U;
    for (const auto& package : core.itemPackages)
    {
        if (package.packageId == kCharacterItemPackageLoot)
        {
            continue;
        }
        for (const auto& item : package.items)
        {
            held += item.itemId == itemId ? item.quantity : 0U;
        }
    }
    return held;
}

// The next loot-list removal saves, or fails, and its reply is lost either way.
void ArmLostRemovalSaveReply(bahamut::tests::harness::ScopedCharacterInterfaceDatabase& dbInterface, bool applied)
{
    auto& db = dbInterface.db;
    db.onNextRealQuery(std::string(kDeleteCharacterInventoryItemSql), [&db, applied]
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
}

std::vector<std::uint64_t> Identities(const std::vector<CharacterInventoryItem>& items)
{
    std::vector<std::uint64_t> identities;
    for (const auto& item : items)
    {
        identities.push_back(item.serverItemId);
    }
    return identities;
}

struct HeldItem
{
    std::uint8_t           slot = 0U;
    CharacterInventoryItem item;
};

HeldItem FindHeld(const std::vector<CharacterInventoryItem>& items, std::uint32_t itemId)
{
    const auto found = std::find_if(items.begin(), items.end(), [itemId](const auto& item)
                                    {
                                        return item.itemId == itemId;
                                    });
    REQUIRE(found != items.end());
    return { static_cast<std::uint8_t>(found - items.begin()), *found };
}

// The stock Transfer tuple: (item, 5, 5, nil, targetActor, nil x4) plus the type-9 echo
// of the item's identity. xivl-client-scripts:docs/loot-item-ui-contract.md
std::vector<std::uint8_t> TransferParams(std::uint32_t senderId, std::uint8_t slot, std::uint8_t itemPackage, std::uint32_t recipientId, std::uint64_t identity)
{
    std::vector<std::uint8_t> params;
    support::AppendLuaItemRef(params, senderId, 0U, slot, itemPackage);
    support::AppendLuaInt32(params, 5);
    support::AppendLuaInt32(params, 5);
    support::AppendLuaNil(params);
    support::AppendLuaActor(params, recipientId);
    for (unsigned i = 0U; i < 4U; ++i)
    {
        support::AppendLuaNil(params);
    }
    params.push_back(support::LUA_PARAM_TYPE9);
    for (const std::uint64_t value : { identity, std::uint64_t{ 0U } })
    {
        for (int shift = 56; shift >= 0; shift -= 8)
        {
            params.push_back(static_cast<std::uint8_t>(value >> shift));
        }
    }
    support::AppendLuaEnd(params);
    return params;
}

bool HasOpcodeInRange(const std::vector<std::uint16_t>& opcodes, MapServerOpcode first, MapServerOpcode last)
{
    return std::any_of(opcodes.begin(), opcodes.end(), [&](std::uint16_t opcode)
                       {
                           return opcode >= static_cast<std::uint16_t>(first) && opcode <= static_cast<std::uint16_t>(last);
                       });
}

std::vector<std::uint16_t> Opcodes(const MapRuntimeResult& drained)
{
    std::vector<std::uint16_t> opcodes;
    for (const auto& packet : drained.clientSends)
    {
        if (const auto opcode = packet.GameOpcode())
        {
            opcodes.push_back(*opcode);
        }
    }
    return opcodes;
}

// Two party members in one content area. OpenCoffer is the real producer: a talk on a
// coffer actor runs its Lua template, whose releaseCofferLoot call lists the sender's
// two items with their hold deadline. A confirmed party of two or more lots on a coffer
// instead of using loot lists, so Party() only records the roster and OpenCoffer applies
// it once the sender's list is filled; the transfer command needs just the live party.
struct TransferFixture
{
    TestApplication app;
    TestPlayer      sender;
    TestPlayer      recipient;
    // Set before OpenCoffer to release a different first item through another template.
    std::uint32_t                        firstItem   = kFirstCofferItem;
    std::string                          cofferClass = "LootListCoffer";
    std::vector<bahamut::ipc::PartySync> parties;

    TransferFixture(std::shared_ptr<const MapStaticData> data, std::size_t recipientLoot, std::uint32_t fillerItemId)
    : app(std::move(data))
    , sender(app, kSessionId)
    , recipient(app, kRecipientSessionId)
    {
        app.UseScriptsRoot("src/test/tests/fixtures/lua/loot_list_coffer");
        app.RegisterCharacter(MakeLootHolder(kSessionId, "Loot Sender", 0U, kSecondCofferItem));
        app.RegisterCharacter(MakeLootHolder(kRecipientSessionId, "Loot Recipient", recipientLoot, fillerItemId));
        REQUIRE(sender.Login().succeeded);
        REQUIRE(recipient.Login().succeeded);
        // The loot list survives until the client ZoneInComplete, which these cases never send.
        for (const auto id : { kSessionId, kRecipientSessionId })
        {
            PlaceInCofferArea(id);
        }
    }

    void PlaceInCofferArea(std::uint32_t id)
    {
        auto* session = app.Runtime().Sessions().GetSession(id);
        REQUIRE((session && session->character));
        session->zoneInComplete                    = true;
        session->zoneId                            = kCofferZoneId;
        session->character->currentZoneId          = kCofferZoneId;
        session->character->currentPrivateArea     = std::string(kCofferAreaName);
        session->character->currentPrivateAreaType = kCofferAreaType;
    }

    void Party(std::vector<std::uint32_t> members, std::uint64_t groupId = kTransferGroupId)
    {
        bahamut::ipc::PartySync sync;
        sync.sessionId      = members.front();
        sync.partyGroupId   = groupId;
        sync.ownerActorId   = members.front();
        sync.memberActorIds = std::move(members);
        parties.push_back(std::move(sync));
    }

    void OpenCoffer()
    {
        auto* owner = app.Runtime().Sessions().GetSession(kSessionId);
        REQUIRE(owner);
        const auto cofferActorId = MakeContentSpawnActorId(kCofferZoneId, 0U, 0U);

        MapContentAreaState area;
        area.contentAreaId          = 0U;
        area.ownerSessionId         = kSessionId;
        area.starterActorId         = kSessionId;
        area.parentZoneId           = kCofferZoneId;
        area.privateAreaType        = kCofferAreaType;
        area.areaName               = std::string(kCofferAreaName);
        area.registrationGeneration = 1U;
        MapContentActorState coffer;
        coffer.contentAreaId          = 0U;
        coffer.actorId                = cofferActorId;
        coffer.actorClassId           = 1000000U;
        coffer.isBattleNpc            = false;
        coffer.uniqueId               = cofferClass;
        coffer.classPath              = "/chara/npc/object/" + cofferClass;
        coffer.className              = cofferClass;
        coffer.registrationGeneration = 1U;
        area.spawnedActorIds.push_back(coffer.actorId);
        area.spawnedActors.push_back(std::move(coffer));
        owner->contentAreas.push_back(std::move(area));

        const auto opened = sender.StartEvent(cofferActorId, "talkDefault", 1U);
        INFO(opened.errorName);
        REQUIRE(opened.succeeded);
        app.Runtime().RetryNormalLoot();
        REQUIRE(LiveLoot(app, kSessionId).size() == 2U);
        REQUIRE(app.Runtime().PendingLootListCount() == 2U);
        for (const auto& sync : parties)
        {
            REQUIRE(app.Runtime().Social().ProcessPartySync(sync).Succeeded());
        }
        DrainBoth();
    }

    void DrainBoth()
    {
        static_cast<void>(app.Runtime().ProcessDrainPendingSends(kSessionId));
        static_cast<void>(app.Runtime().ProcessDrainPendingSends(kRecipientSessionId));
    }

    HeldItem SenderFirst()
    {
        return FindHeld(LiveLoot(app, kSessionId), firstItem);
    }

    AirshipInventoryStatus InventoryStatusFor(std::uint32_t id)
    {
        const auto* session = app.Runtime().Sessions().GetSession(id);
        REQUIRE(session);
        return session->airshipInventoryStatus;
    }

    bahamut::test::EventCallResult Transfer(const HeldItem& held, std::uint64_t identity, std::uint8_t itemPackage = 5U)
    {
        return TransferBetween(sender, kSessionId, held, kRecipientSessionId, identity, itemPackage);
    }

    static bahamut::test::EventCallResult TransferBetween(TestPlayer& from, std::uint32_t fromId, const HeldItem& held, std::uint32_t toId, std::uint64_t identity, std::uint8_t itemPackage = 5U)
    {
        return from.StartEvent(fromId, "commandContent", 0U, bahamut::map::kStaticActorIdBase | kTransferCommand, TransferParams(fromId, held.slot, itemPackage, toId, identity));
    }

    void RequireNothingMoved(const bahamut::test::EventCallResult& call, const std::vector<CharacterInventoryItem>& senderBefore, const std::vector<CharacterInventoryItem>& recipientBefore)
    {
        INFO(call.errorName);
        CHECK(call.succeeded);
        CHECK(Identities(SavedLoot(kSessionId)) == Identities(senderBefore));
        CHECK(Identities(SavedLoot(kRecipientSessionId)) == Identities(recipientBefore));
        CHECK(Identities(LiveLoot(app, kSessionId)) == Identities(senderBefore));
        CHECK(Identities(LiveLoot(app, kRecipientSessionId)) == Identities(recipientBefore));
        CHECK(app.Runtime().PendingLootListCount() == 2U);
        const auto recipientSends = Opcodes(app.Runtime().ProcessDrainPendingSends(kRecipientSessionId));
        CHECK_FALSE(HasOpcodeInRange(recipientSends, MapServerOpcode::GameMessageWithActor1, MapServerOpcode::GameMessageWithActor5));
        const auto* session = app.Runtime().Sessions().GetSession(kSessionId);
        REQUIRE(session);
        CHECK(session->currentEventName.empty());
    }
};

} // namespace

TEST_CASE("Loot-list transfer gives the exact coffer item to a party member", "[map][loot][inventory][database][loot-list]")
{
    const auto itemPackage = static_cast<std::uint8_t>(GENERATE(4, 5));
    INFO("item reference package: " << static_cast<unsigned>(itemPackage));
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.Party({ kSessionId, kRecipientSessionId });
    fixture.OpenCoffer();
    const auto first = fixture.SenderFirst();
    REQUIRE(first.item.serverItemId != 0U);

    const auto call = fixture.Transfer(first, first.item.serverItemId, itemPackage);
    INFO(call.errorName);
    REQUIRE(call.succeeded);

    const auto kept = SavedLoot(kSessionId);
    REQUIRE(kept.size() == 1U);
    CHECK(kept[0].itemId == kSecondCofferItem);
    const auto given = SavedLoot(kRecipientSessionId);
    REQUIRE(given.size() == 1U);
    CHECK(given[0].serverItemId == first.item.serverItemId);
    CHECK(given[0].itemId == kFirstCofferItem);
    CHECK(LiveLoot(fixture.app, kSessionId).size() == 1U);
    CHECK(Identities(LiveLoot(fixture.app, kRecipientSessionId)) == Identities(given));

    std::vector<std::uint16_t> senderSends;
    for (const auto& send : call.clientSends)
    {
        senderSends.push_back(send.opcode);
    }
    const auto senderPending    = Opcodes(fixture.app.Runtime().ProcessDrainPendingSends(kSessionId));
    const auto recipientPending = Opcodes(fixture.app.Runtime().ProcessDrainPendingSends(kRecipientSessionId));
    senderSends.insert(senderSends.end(), senderPending.begin(), senderPending.end());
    CHECK(HasOpcodeInRange(senderSends, MapServerOpcode::InventoryRemoveX01, MapServerOpcode::InventoryRemoveX64));
    CHECK(HasOpcodeInRange(senderSends, MapServerOpcode::GameMessageWithActor1, MapServerOpcode::GameMessageWithActor5));
    CHECK(HasOpcodeInRange(recipientPending, MapServerOpcode::InventoryListX01, MapServerOpcode::InventoryListX64));
    CHECK(HasOpcodeInRange(recipientPending, MapServerOpcode::GameMessageWithActor1, MapServerOpcode::GameMessageWithActor5));
    const auto* session = fixture.app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE(session);
    CHECK(session->currentEventName.empty());

    // The gift keeps the coffer's hold deadline, so the recipient's copy auto-sorts out of its list.
    CHECK(fixture.app.Runtime().PendingLootListCount() == 2U);
    fixture.app.AdvanceMobTick(NowMillis() + kPastHoldMillis);
    CHECK(LiveLoot(fixture.app, kRecipientSessionId).empty());
    CHECK(LiveLoot(fixture.app, kSessionId).empty());
}

TEST_CASE("Loot-list transfer refuses a recipient outside the sender party", "[map][loot][inventory][database][loot-list]")
{
    const bool otherParty = GENERATE(false, true);
    INFO("recipient in another party: " << otherParty);
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    if (otherParty)
    {
        fixture.Party({ kSessionId }, kTransferGroupId);
        fixture.Party({ kRecipientSessionId }, kTransferGroupId + 1U);
    }
    fixture.OpenCoffer();
    const auto first  = fixture.SenderFirst();
    const auto before = SavedLoot(kSessionId);
    fixture.RequireNothingMoved(fixture.Transfer(first, first.item.serverItemId), before, {});
}

TEST_CASE("Loot-list transfer refuses a recipient with a full loot list", "[map][loot][inventory][database][loot-list]")
{
    const auto      capacity = static_cast<std::size_t>(GetCharacterItemPackageCapacity(kCharacterItemPackageLoot).value());
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), capacity, kSecondCofferItem);
    fixture.Party({ kSessionId, kRecipientSessionId });
    fixture.OpenCoffer();
    const auto first           = fixture.SenderFirst();
    const auto senderBefore    = SavedLoot(kSessionId);
    const auto recipientBefore = SavedLoot(kRecipientSessionId);
    REQUIRE(recipientBefore.size() == capacity);
    fixture.RequireNothingMoved(fixture.Transfer(first, first.item.serverItemId), senderBefore, recipientBefore);
}

TEST_CASE("Loot-list transfer refuses a recipient who already holds a unique copy", "[map][loot][inventory][database][loot-list]")
{
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 1U, kRareCofferItem);
    fixture.firstItem   = kRareCofferItem;
    fixture.cofferClass = "LootListRareCoffer";
    fixture.Party({ kSessionId, kRecipientSessionId });
    fixture.OpenCoffer();
    const auto first           = fixture.SenderFirst();
    const auto senderBefore    = SavedLoot(kSessionId);
    const auto recipientBefore = SavedLoot(kRecipientSessionId);
    REQUIRE(recipientBefore.size() == 1U);
    REQUIRE(recipientBefore[0].itemId == kRareCofferItem);
    fixture.RequireNothingMoved(fixture.Transfer(first, first.item.serverItemId), senderBefore, recipientBefore);
}

TEST_CASE("Loot-list transfer refuses a reply that names another item", "[map][loot][inventory][database][loot-list]")
{
    // 0: the same reply again after the gift compacted the slot; 1: the echoed identity
    // belongs to the sender's other item.
    const auto mode = GENERATE(0, 1);
    INFO("mode: " << mode);
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.Party({ kSessionId, kRecipientSessionId });
    fixture.OpenCoffer();
    const auto first = fixture.SenderFirst();
    const auto other = FindHeld(LiveLoot(fixture.app, kSessionId), kSecondCofferItem);
    REQUIRE(first.slot != other.slot);

    if (mode == 0)
    {
        REQUIRE(fixture.Transfer(first, first.item.serverItemId).succeeded);
        fixture.DrainBoth();
        // The second coffer item now sits in the slot the first one vacated.
        const auto senderBefore    = SavedLoot(kSessionId);
        const auto recipientBefore = SavedLoot(kRecipientSessionId);
        REQUIRE(senderBefore.size() == 1U);
        REQUIRE(senderBefore[0].itemId == kSecondCofferItem);
        REQUIRE(recipientBefore.size() == 1U);
        fixture.RequireNothingMoved(fixture.Transfer(first, first.item.serverItemId), senderBefore, recipientBefore);
        return;
    }
    const auto senderBefore = SavedLoot(kSessionId);
    fixture.RequireNothingMoved(fixture.Transfer(first, other.item.serverItemId), senderBefore, {});
}

TEST_CASE("Loot-list transfer lost save reply holds both sessions until reload applies the move", "[map][loot][inventory][database][loot-list]")
{
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.Party({ kSessionId, kRecipientSessionId });
    fixture.OpenCoffer();
    const auto first = fixture.SenderFirst();
    REQUIRE(first.item.serverItemId != 0U);

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    ArmLostRemovalSaveReply(dbInterface, true);
    const auto call = fixture.Transfer(first, first.item.serverItemId);
    INFO(call.errorName);
    CHECK(call.succeeded);

    // The move is saved, but neither live inventory is published or released.
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::CacheResyncRequired);
    CHECK(fixture.InventoryStatusFor(kRecipientSessionId) == AirshipInventoryStatus::CacheResyncRequired);
    CHECK(LiveLoot(fixture.app, kSessionId).size() == 2U);
    CHECK(LiveLoot(fixture.app, kRecipientSessionId).empty());
    REQUIRE(SavedLoot(kSessionId).size() == 1U);
    REQUIRE(SavedLoot(kRecipientSessionId).size() == 1U);
    CHECK(SavedLoot(kRecipientSessionId)[0].serverItemId == first.item.serverItemId);

    fixture.app.Runtime().TickInventoryReload();
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::Current);
    CHECK(fixture.InventoryStatusFor(kRecipientSessionId) == AirshipInventoryStatus::Current);
    CHECK(Identities(LiveLoot(fixture.app, kSessionId)) == Identities(SavedLoot(kSessionId)));
    CHECK(Identities(LiveLoot(fixture.app, kRecipientSessionId)) == Identities(SavedLoot(kRecipientSessionId)));
    // One copy of the exact instance exists, held by the recipient.
    const auto senderIdentities = Identities(LiveLoot(fixture.app, kSessionId));
    CHECK(std::find(senderIdentities.begin(), senderIdentities.end(), first.item.serverItemId) == senderIdentities.end());
    CHECK(Identities(LiveLoot(fixture.app, kRecipientSessionId)) == std::vector<std::uint64_t>{ first.item.serverItemId });
}

TEST_CASE("Loot-list release lost save reply awards the frozen recipient once", "[map][loot][inventory][database][loot-list]")
{
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.OpenCoffer();
    // The removals keep their item_instances rows, so the fixture must know the ids first.
    fixture.app.TrackRuntimeItemIdsForCleanup(kSessionId);
    auto&       runtime = fixture.app.Runtime();
    std::size_t draws   = 0U;
    runtime.SetLootListRecipientDraw([&draws](std::size_t)
                                     {
                                         ++draws;
                                         return std::size_t{ 0U };
                                     });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    ArmLostRemovalSaveReply(dbInterface, true);

    const auto past = NowMillis() + kPastHoldMillis;
    runtime.TickLootList(past);
    // The removal saved behind the lost reply: held, drawn once, nothing awarded yet.
    CHECK(draws == 1U);
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::CacheResyncRequired);
    CHECK(SavedLoot(kSessionId).size() == 1U);
    CHECK(HeldOutsideLoot(*fixture.app.Runtime().Sessions().GetSession(kSessionId)->character, kFirstCofferItem) == 0U);
    runtime.TickLootList(past);
    CHECK(draws == 1U);
    CHECK(HeldOutsideLoot(*fixture.app.Runtime().Sessions().GetSession(kSessionId)->character, kFirstCofferItem) == 0U);

    runtime.TickInventoryReload();
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::Current);
    runtime.TickLootList(past);
    runtime.RetryNormalLoot();
    runtime.TickLootList(past);
    // The frozen draw is not repeated, and the next coffer entry draws once.
    CHECK(draws == 2U);
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    const auto* live = fixture.app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE((live && live->character));
    const auto requireAwardedOnce = [](const CharacterCore& core)
    {
        CHECK(HeldOutsideLoot(core, kFirstCofferItem) == 1U);
        CHECK(HeldOutsideLoot(core, kSecondCofferItem) == 1U);
        CHECK(LootCount(core) == 0U);
    };
    requireAwardedOnce(*live->character);
    requireAwardedOnce(*loaded.character);
    runtime.TickLootList(past);
    CHECK(draws == 2U);
    CHECK(HeldOutsideLoot(*live->character, kFirstCofferItem) == 1U);
    CHECK(runtime.PendingLootListCount() == 0U);
}

TEST_CASE("Loot-list release that rolled back behind a lost reply redraws", "[map][loot][inventory][database][loot-list]")
{
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.OpenCoffer();
    // The removals keep their item_instances rows, so the fixture must know the ids first.
    fixture.app.TrackRuntimeItemIdsForCleanup(kSessionId);
    auto&       runtime = fixture.app.Runtime();
    std::size_t draws   = 0U;
    runtime.SetLootListRecipientDraw([&draws](std::size_t)
                                     {
                                         ++draws;
                                         return std::size_t{ 0U };
                                     });
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    ArmLostRemovalSaveReply(dbInterface, false);

    const auto past = NowMillis() + kPastHoldMillis;
    runtime.TickLootList(past);
    CHECK(draws == 1U);
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::CacheResyncRequired);

    runtime.TickInventoryReload();
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::Current);
    // The reply was lost without the save applying, so the item is still listed.
    const auto* live = fixture.app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE((live && live->character));
    CHECK(LootCount(*live->character) == 2U);
    CHECK(HeldOutsideLoot(*live->character, kFirstCofferItem) == 0U);
    CHECK(draws == 1U);

    // Both coffer entries draw in this tick, the rolled-back one for a second time.
    runtime.TickLootList(past);
    runtime.RetryNormalLoot();
    runtime.TickLootList(past);
    CHECK(draws == 3U);
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    const auto requireAwardedOnce = [](const CharacterCore& core)
    {
        CHECK(HeldOutsideLoot(core, kFirstCofferItem) == 1U);
        CHECK(HeldOutsideLoot(core, kSecondCofferItem) == 1U);
        CHECK(LootCount(core) == 0U);
    };
    requireAwardedOnce(*live->character);
    requireAwardedOnce(*loaded.character);
}

TEST_CASE("Leaving content with a lost save reply still obtains the item once", "[map][loot][inventory][database][loot-list]")
{
    TestApplication           app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::PlayerSpec spec;
    spec.sessionId     = kSessionId;
    spec.name          = "Loot Leaver";
    CharacterCore core = bahamut::test::MakeTestCharacter(spec);
    LootPackage(core).items.push_back(fixtures::MakeInventoryItem(0U, kFirstCofferItem, 1U));
    LootPackage(core).items.push_back(fixtures::MakeInventoryItem(0U, kSecondCofferItem, 1U));
    app.RegisterCharacter(std::move(core));
    TestPlayer player(app, kSessionId);
    REQUIRE(player.Login().succeeded);
    auto* session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    REQUIRE(LootCount(*session->character) == 2U);
    // The obtain removals keep their item_instances rows, so the fixture must know the ids first.
    app.TrackRuntimeItemIdsForCleanup(kSessionId);
    // Leaving a content instance is what marks the loot list to be obtained, not cleared.
    session->character->currentContentInstanceId = 1U;
    REQUIRE(player.GotoZone(130U));

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    ArmLostRemovalSaveReply(dbInterface, true);
    const auto packet = BuildZoneInCompletePacket(kSessionId, 0U, 0U);
    REQUIRE(packet.has_value());
    REQUIRE(fixtures::ProcessClientSubPacket(app.Runtime(), *packet).Succeeded());
    auto& runtime = app.Runtime();
    session       = runtime.Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    CHECK(SavedLoot(kSessionId).size() == 1U);

    runtime.TickInventoryReload();
    runtime.TickLootList(NowMillis());
    runtime.RetryNormalLoot();
    runtime.TickLootList(NowMillis());
    session = runtime.Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    const auto requireAwardedOnce = [](const CharacterCore& core)
    {
        CHECK(HeldOutsideLoot(core, kFirstCofferItem) == 1U);
        CHECK(HeldOutsideLoot(core, kSecondCofferItem) == 1U);
        CHECK(LootCount(core) == 0U);
    };
    requireAwardedOnce(*session->character);
    requireAwardedOnce(*loaded.character);
    CHECK(runtime.PendingLootListCount() == 0U);
}

TEST_CASE("Zone-in after a lost save reply on a release keeps the award", "[map][loot][inventory][database][loot-list]")
{
    const bool applied = GENERATE(true, false);
    INFO("removal saved behind the lost reply: " << applied);
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.OpenCoffer();
    // The removals keep their item_instances rows, so the fixture must know the ids first.
    fixture.app.TrackRuntimeItemIdsForCleanup(kSessionId);
    auto&                                                     runtime = fixture.app.Runtime();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    ArmLostRemovalSaveReply(dbInterface, applied);

    const auto past = NowMillis() + kPastHoldMillis;
    runtime.TickLootList(past);
    runtime.TickInventoryReload();
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::Current);

    // The client's zone-in clears the list before the next tick; only that route is under test.
    const auto packet = BuildZoneInCompletePacket(kSessionId, 0U, 0U);
    REQUIRE(packet.has_value());
    static_cast<void>(fixtures::ProcessClientSubPacket(runtime, *packet));
    CHECK(LiveLoot(fixture.app, kSessionId).empty());

    runtime.TickLootList(past);
    runtime.RetryNormalLoot();
    runtime.TickLootList(past);
    // A saved removal is awarded once; a rolled-back one was cleared as lost with the list.
    const std::uint32_t expectedFirst = applied ? 1U : 0U;
    const auto          loaded        = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    const auto* live = runtime.Sessions().GetSession(kSessionId);
    REQUIRE((live && live->character));
    const auto requireOutcome = [expectedFirst](const CharacterCore& core)
    {
        CHECK(HeldOutsideLoot(core, kFirstCofferItem) == expectedFirst);
        CHECK(HeldOutsideLoot(core, kSecondCofferItem) == 0U);
        CHECK(LootCount(core) == 0U);
    };
    requireOutcome(*live->character);
    requireOutcome(*loaded.character);
    CHECK(runtime.PendingLootListCount() == 0U);
}

TEST_CASE("Loot-list transfer refuses a frozen item", "[map][loot][inventory][database][loot-list]")
{
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.Party({ kSessionId, kRecipientSessionId });
    fixture.OpenCoffer();
    auto&                                                     runtime = fixture.app.Runtime();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    ArmLostRemovalSaveReply(dbInterface, false);

    // The release draws and loses its reply without saving; reload runs but no tick settles it.
    runtime.TickLootList(NowMillis() + kPastHoldMillis);
    runtime.TickInventoryReload();
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::Current);
    const auto first = fixture.SenderFirst();
    REQUIRE(first.item.serverItemId != 0U);
    const auto senderBefore = SavedLoot(kSessionId);
    REQUIRE(senderBefore.size() == 2U);

    fixture.RequireNothingMoved(fixture.Transfer(first, first.item.serverItemId), senderBefore, {});
}

TEST_CASE("Loot-list release lost save reply waits for the owner to return", "[map][loot][inventory][database][loot-list]")
{
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.OpenCoffer();
    // The removals keep their item_instances rows, so the fixture must know the ids first.
    fixture.app.TrackRuntimeItemIdsForCleanup(kSessionId);
    auto&                                                     runtime = fixture.app.Runtime();
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    ArmLostRemovalSaveReply(dbInterface, true);

    const auto past = NowMillis() + kPastHoldMillis;
    runtime.TickLootList(past);
    runtime.TickInventoryReload();
    CHECK(fixture.InventoryStatusFor(kSessionId) == AirshipInventoryStatus::Current);

    // The owner leaves after the removal saved and before any tick awards it.
    bahamut::ipc::SessionEnd end;
    end.sessionId                   = kSessionId;
    end.worldRegistrationGeneration = runtime.Sessions().GetSession(kSessionId)->worldRegistrationGeneration;
    REQUIRE(runtime.ProcessSessionEnd(end).Succeeded());
    runtime.TickLootList(past);
    CHECK(runtime.PendingLootListCount() == 1U);
    CHECK(runtime.Sessions().GetSession(kSessionId) == nullptr);

    REQUIRE(fixture.sender.Login().succeeded);
    runtime.TickLootList(past);
    runtime.RetryNormalLoot();
    runtime.TickLootList(past);
    const auto* live = runtime.Sessions().GetSession(kSessionId);
    REQUIRE((live && live->character));
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    CHECK(HeldOutsideLoot(*live->character, kFirstCofferItem) == 1U);
    CHECK(HeldOutsideLoot(*loaded.character, kFirstCofferItem) == 1U);
    CHECK(bahamut::test::CountGameMessages(runtime.ProcessDrainPendingSends(kSessionId).clientSends, kYouUnableObtain) == 0U);
    CHECK(runtime.PendingLootListCount() == 0U);
}
