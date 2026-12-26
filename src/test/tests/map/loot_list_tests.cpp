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
#include <cstddef>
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

constexpr std::uint16_t kYouObtain     = 25047U;
constexpr std::uint16_t kBagFull       = 25108U;
constexpr std::uint16_t kItemDiscarded = 25026U;

constexpr std::uint32_t kFillerItem    = 8030001U; // unstackable
constexpr std::uint32_t kSwordItem     = 4030001U; // unstackable, with durability
constexpr std::uint32_t kDoubletItem   = 8030002U; // unstackable
constexpr std::uint32_t kNoCatalogItem = 9999999U;

CharacterItemPackage& Package(CharacterCore& core, std::uint16_t packageId)
{
    auto* package = FindCharacterItemPackage(core, packageId);
    REQUIRE(package != nullptr);
    return *package;
}

std::size_t BagCapacity()
{
    return static_cast<std::size_t>(GetCharacterItemPackageCapacity(kCharacterItemPackageNormal).value());
}

// A bag with the given number of free slots and the given loot list.
CharacterCore MakeZoner(std::size_t freeSlots, const std::vector<CharacterInventoryItem>& listed)
{
    CharacterCore core = MakeLootHolder(kSessionId, "Loot Zoner", 0U, kFillerItem);
    auto&         bag  = Package(core, kCharacterItemPackageNormal);
    for (std::size_t i = freeSlots; i < BagCapacity(); ++i)
    {
        bag.items.push_back(fixtures::MakeInventoryItem(0U, kFillerItem, 1U));
    }
    LootPackage(core).items = listed;
    return core;
}

std::vector<bahamut::protocol::SubPacket> CompleteZoneInAndDrain(TestApplication& app)
{
    static_cast<void>(app.Runtime().ProcessDrainPendingSends(kSessionId));
    const auto packet = BuildZoneInCompletePacket(kSessionId, 0U, 0xFFFFFFFFU);
    REQUIRE(packet.has_value());
    const auto processed = fixtures::ProcessClientSubPacket(app.Runtime(), *packet);
    REQUIRE(processed.Succeeded());
    auto       sends   = processed.clientSends;
    const auto pending = app.Runtime().ProcessDrainPendingSends(kSessionId).clientSends;
    sends.insert(sends.end(), pending.begin(), pending.end());
    return sends;
}

// The zone-in loot texts in send order.
std::vector<std::uint16_t> LootTexts(const std::vector<bahamut::protocol::SubPacket>& sends)
{
    std::vector<std::uint16_t> texts;
    for (const auto& send : sends)
    {
        const auto view = bahamut::test::ReadGameMessage(send);
        if (view && (view->textId == kYouObtain || view->textId == kBagFull || view->textId == kItemDiscarded))
        {
            texts.push_back(view->textId);
        }
    }
    return texts;
}

bool NamesItem(const bahamut::protocol::SubPacket& send, std::uint32_t itemId, std::uint32_t quantity)
{
    std::vector<std::uint8_t> expected;
    support::AppendLuaItem(expected, itemId, quantity, 1U);
    support::AppendLuaEnd(expected);
    const auto view = bahamut::test::ReadGameMessage(send);
    return view && send.payload.size() >= view->paramsOffset + expected.size() &&
           std::equal(expected.begin(), expected.end(), send.payload.begin() + static_cast<std::ptrdiff_t>(view->paramsOffset));
}

std::uint32_t HeldIn(const CharacterCore& core, std::uint16_t packageId, std::uint32_t itemId)
{
    std::uint32_t held    = 0U;
    const auto*   package = FindCharacterItemPackage(core, packageId);
    if (package != nullptr)
    {
        for (const auto& item : package->items)
        {
            held += item.itemId == itemId ? item.quantity : 0U;
        }
    }
    return held;
}

// The live and the saved character, in that order.
std::vector<CharacterCore> LiveAndSaved(TestApplication& app)
{
    const auto* session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    return { *session->character, *loaded.character };
}

void LogInZoner(TestApplication& app, TestPlayer& player, std::size_t freeSlots, const std::vector<CharacterInventoryItem>& listed)
{
    app.RegisterCharacter(MakeZoner(freeSlots, listed));
    const auto login = player.Login();
    INFO(login.errorName);
    REQUIRE(login.succeeded);
    REQUIRE(LiveLoot(app, kSessionId).size() == listed.size());
    const auto* session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    const auto* bag = FindCharacterItemPackage(*session->character, kCharacterItemPackageNormal);
    REQUIRE(bag != nullptr);
    REQUIRE(bag->items.size() == BagCapacity() - freeSlots);
    // Moved and discarded items keep their item_instances rows.
    app.TrackRuntimeItemIdsForCleanup(kSessionId);
}

// Two party members in one content area. OpenCoffer is the real producer: a talk on a
// coffer actor runs its Lua template, whose releaseCofferLoot call lists the sender's
// two items with their hold deadline. A confirmed party of two or more draws a member
// for each coffer item, so Party() only records the roster and OpenCoffer applies it
// once the sender's list is filled; the transfer command needs just the live party.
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
        // The loot list survives until the client ZoneInComplete, which the party cases never send.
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

    // Places the coffer on the sender and talks to it.
    bahamut::test::EventCallResult TalkToCoffer()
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
        coffer.position               = owner->character->position;
        area.spawnedActorIds.push_back(coffer.actorId);
        area.spawnedActors.push_back(std::move(coffer));
        owner->contentAreas.push_back(std::move(area));

        return sender.StartEvent(cofferActorId, "talkDefault", 1U);
    }

    void OpenCoffer()
    {
        const auto opened = TalkToCoffer();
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

TEST_CASE("Zone-in moves what fits from the loot list and discards the rest", "[map][loot][inventory][database][loot-list]")
{
    // Login and a later zone change follow the same rule.
    const bool zoneChange = GENERATE(false, true);
    INFO("zone change: " << zoneChange);
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    TestPlayer      player(app, kSessionId);
    LogInZoner(app, player, 1U, { fixtures::MakeInventoryItem(0U, kSwordItem, 1U), fixtures::MakeInventoryItem(0U, kDoubletItem, 1U) });
    if (zoneChange)
    {
        REQUIRE(player.GotoZone(130U));
    }

    const auto sends = CompleteZoneInAndDrain(app);
    CHECK(LootTexts(sends) == std::vector<std::uint16_t>{ kYouObtain, kBagFull, kItemDiscarded });
    for (const auto& send : sends)
    {
        const auto view = bahamut::test::ReadGameMessage(send);
        if (view && view->textId == kBagFull)
        {
            CHECK(send.GameOpcode() == static_cast<std::uint16_t>(MapServerOpcode::GameMessageWithoutActor1));
        }
        if (view && view->textId == kItemDiscarded)
        {
            CHECK(NamesItem(send, kDoubletItem, 1U));
        }
    }
    for (const auto& core : LiveAndSaved(app))
    {
        CHECK(LootCount(core) == 0U);
        CHECK(HeldIn(core, kCharacterItemPackageNormal, kSwordItem) == 1U);
        CHECK(HeldOutsideLoot(core, kDoubletItem) == 0U);
    }
    CHECK(app.Runtime().PendingLootListCount() == 0U);

    // A repeated zone-in complete says nothing more.
    CHECK(LootTexts(CompleteZoneInAndDrain(app)).empty());
}

TEST_CASE("Zone-in with a full bag discards in slot order", "[map][loot][inventory][database][loot-list]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    TestPlayer      player(app, kSessionId);
    LogInZoner(app, player, 0U, { fixtures::MakeInventoryItem(0U, kSwordItem, 1U), fixtures::MakeInventoryItem(0U, kDoubletItem, 1U) });

    const auto sends = CompleteZoneInAndDrain(app);
    CHECK(LootTexts(sends) == std::vector<std::uint16_t>{ kBagFull, kItemDiscarded, kBagFull, kItemDiscarded });
    std::vector<std::uint32_t> discarded;
    std::size_t                lastInventory = 0U;
    std::size_t                firstText     = sends.size();
    for (std::size_t index = 0U; index < sends.size(); ++index)
    {
        const auto opcode = sends[index].GameOpcode();
        const auto view   = bahamut::test::ReadGameMessage(sends[index]);
        if (opcode && *opcode >= static_cast<std::uint16_t>(MapServerOpcode::InventoryRemoveX01) &&
            *opcode <= static_cast<std::uint16_t>(MapServerOpcode::InventoryRemoveX64))
        {
            lastInventory = index;
        }
        if (view && (view->textId == kBagFull || view->textId == kItemDiscarded))
        {
            firstText = std::min(firstText, index);
            if (view->textId == kItemDiscarded)
            {
                discarded.push_back(NamesItem(sends[index], kSwordItem, 1U) ? kSwordItem : NamesItem(sends[index], kDoubletItem, 1U) ? kDoubletItem
                                                                                                                                     : 0U);
            }
        }
    }
    CHECK(discarded == std::vector<std::uint32_t>{ kSwordItem, kDoubletItem });
    CHECK(lastInventory != 0U);
    CHECK(lastInventory < firstText);
    for (const auto& core : LiveAndSaved(app))
    {
        CHECK(LootCount(core) == 0U);
        CHECK(HeldOutsideLoot(core, kSwordItem) == 0U);
        CHECK(HeldOutsideLoot(core, kDoubletItem) == 0U);
    }
}

TEST_CASE("Zone-in merges a listed stack into a full bag", "[map][loot][inventory][database][loot-list]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    TestPlayer      player(app, kSessionId);
    CharacterCore   core = MakeZoner(1U, { fixtures::MakeInventoryItem(0U, kSkinItemId, 2U) });
    Package(core, kCharacterItemPackageNormal).items.push_back(fixtures::MakeInventoryItem(0U, kSkinItemId, 1U));
    app.RegisterCharacter(std::move(core));
    REQUIRE(player.Login().succeeded);
    app.TrackRuntimeItemIdsForCleanup(kSessionId);

    CHECK(LootTexts(CompleteZoneInAndDrain(app)) == std::vector<std::uint16_t>{ kYouObtain });
    for (const auto& held : LiveAndSaved(app))
    {
        CHECK(LootCount(held) == 0U);
        CHECK(HeldIn(held, kCharacterItemPackageNormal, kSkinItemId) == 3U);
    }
}

TEST_CASE("Zone-in puts a listed crystal in the currency package despite a full bag", "[map][loot][inventory][database][loot-list]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    TestPlayer      player(app, kSessionId);
    LogInZoner(app, player, 0U, { fixtures::MakeInventoryItem(0U, kSecondCofferItem, 3U) });

    CHECK(LootTexts(CompleteZoneInAndDrain(app)) == std::vector<std::uint16_t>{ kYouObtain });
    for (const auto& core : LiveAndSaved(app))
    {
        CHECK(LootCount(core) == 0U);
        CHECK(HeldIn(core, kCharacterItemPackageCurrencyCrystals, kSecondCofferItem) == 3U);
    }
}

TEST_CASE("Zone-in discards a second copy of a Rare item", "[map][loot][inventory][database][loot-list]")
{
    const bool          alreadyHeld = GENERATE(true, false);
    const std::uint32_t listedCount = alreadyHeld ? 1U : 2U;
    INFO("copy already in the bag: " << alreadyHeld);
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    TestPlayer      player(app, kSessionId);
    CharacterCore   core = MakeZoner(BagCapacity(), std::vector<CharacterInventoryItem>(listedCount, fixtures::MakeInventoryItem(0U, kRareCofferItem, 1U)));
    if (alreadyHeld)
    {
        Package(core, kCharacterItemPackageNormal).items.push_back(fixtures::MakeInventoryItem(0U, kRareCofferItem, 1U));
    }
    app.RegisterCharacter(std::move(core));
    REQUIRE(player.Login().succeeded);
    REQUIRE(LiveLoot(app, kSessionId).size() == listedCount);
    app.TrackRuntimeItemIdsForCleanup(kSessionId);

    const auto expected = alreadyHeld ? std::vector<std::uint16_t>{ kItemDiscarded } : std::vector<std::uint16_t>{ kYouObtain, kItemDiscarded };
    CHECK(LootTexts(CompleteZoneInAndDrain(app)) == expected);
    for (const auto& held : LiveAndSaved(app))
    {
        CHECK(LootCount(held) == 0U);
        CHECK(HeldOutsideLoot(held, kRareCofferItem) == 1U);
    }
}

TEST_CASE("Zone-in moves an unstackable item as the same instance", "[map][loot][inventory][database][loot-list]")
{
    auto                   listed = fixtures::MakeInventoryItem(0U, kSwordItem, 1U);
    CharacterItemModifiers modifiers;
    modifiers.durability = 1234U;
    listed.modifiers     = modifiers;
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    TestPlayer      player(app, kSessionId);
    LogInZoner(app, player, 1U, { listed });
    const auto identity = LiveLoot(app, kSessionId).front().serverItemId;
    REQUIRE(identity != 0U);

    static_cast<void>(CompleteZoneInAndDrain(app));
    for (const auto& core : LiveAndSaved(app))
    {
        const auto* bag = FindCharacterItemPackage(core, kCharacterItemPackageNormal);
        REQUIRE(bag != nullptr);
        const auto moved = FindHeld(bag->items, kSwordItem).item;
        CHECK(moved.serverItemId == identity);
        REQUIRE(moved.modifiers.has_value());
        CHECK(moved.modifiers->durability == 1234U);
    }
}

TEST_CASE("Zone-in keeps the loot list when its save fails and finishes on the next tick", "[map][loot][inventory][database][loot-list]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    TestPlayer      player(app, kSessionId);
    LogInZoner(app, player, 1U, { fixtures::MakeInventoryItem(0U, kSwordItem, 1U), fixtures::MakeInventoryItem(0U, kDoubletItem, 1U) });

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    dbInterface.db.onFailureOnce(std::string(kDeleteCharacterInventoryItemSql), 1U);
    CHECK(LootTexts(CompleteZoneInAndDrain(app)).empty());
    CHECK(LiveLoot(app, kSessionId).size() == 2U);
    CHECK(SavedLoot(kSessionId).size() == 2U);

    app.Runtime().TickLootList(NowMillis());
    CHECK(LootTexts(app.Runtime().ProcessDrainPendingSends(kSessionId).clientSends) == std::vector<std::uint16_t>{ kYouObtain, kBagFull, kItemDiscarded });
    for (const auto& core : LiveAndSaved(app))
    {
        CHECK(LootCount(core) == 0U);
        CHECK(HeldOutsideLoot(core, kSwordItem) == 1U);
    }
}

TEST_CASE("Zone-in leaves an item without a catalog row in the loot list", "[map][loot][inventory][database][loot-list]")
{
    TestApplication app{ bahamut::test::ProductionMapStaticData() };
    TestPlayer      player(app, kSessionId);
    LogInZoner(app, player, 2U, { fixtures::MakeInventoryItem(0U, kNoCatalogItem, 1U), fixtures::MakeInventoryItem(0U, kSwordItem, 1U) });

    CHECK(LootTexts(CompleteZoneInAndDrain(app)) == std::vector<std::uint16_t>{ kYouObtain });
    app.Runtime().TickLootList(NowMillis());
    CHECK(LootTexts(app.Runtime().ProcessDrainPendingSends(kSessionId).clientSends).empty());
    for (const auto& core : LiveAndSaved(app))
    {
        CHECK(LootCount(core) == 1U);
        CHECK(HeldIn(core, kCharacterItemPackageLoot, kNoCatalogItem) == 1U);
        CHECK(HeldOutsideLoot(core, kSwordItem) == 1U);
    }
}

TEST_CASE("Loot-list transfer gives the exact coffer item to a party member", "[map][loot][inventory][database][loot-list]")
{
    const auto itemPackage = static_cast<std::uint8_t>(GENERATE(4, 5));
    const bool confirmed   = GENERATE(false, true);
    INFO("item reference package: " << static_cast<unsigned>(itemPackage) << ", confirmed party " << confirmed);
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.Party({ kSessionId, kRecipientSessionId });
    if (confirmed)
    {
        // Both items are drawn to the sender.
        REQUIRE(fixture.app.Runtime().Social().ProcessPartySync(fixture.parties.front()).Succeeded());
        fixture.app.Runtime().SetLootListRecipientDraw([](std::size_t)
                                                       {
                                                           return std::size_t{ 0U };
                                                       });
    }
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

    // The gift keeps the coffer's hold deadline, and the hold sorts it to its new owner.
    CHECK(fixture.app.Runtime().PendingLootListCount() == 2U);
    fixture.app.AdvanceMobTick(NowMillis() + kPastHoldMillis);
    CHECK(LiveLoot(fixture.app, kRecipientSessionId).empty());
    CHECK(LiveLoot(fixture.app, kSessionId).empty());
    const auto giver    = LoadCharacterCore(kSessionId);
    const auto receiver = LoadCharacterCore(kRecipientSessionId);
    REQUIRE((giver.Succeeded() && receiver.Succeeded()));
    CHECK(HeldOutsideLoot(*receiver.character, kFirstCofferItem) == 1U);
    CHECK(HeldOutsideLoot(*giver.character, kFirstCofferItem) == 0U);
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

TEST_CASE("Zone-in with a lost save reply moves each item once", "[map][loot][inventory][database][loot-list]")
{
    const bool applied = GENERATE(true, false);
    INFO("batch saved behind the lost reply: " << applied);
    TestApplication           app{ bahamut::test::ProductionMapStaticData() };
    bahamut::test::PlayerSpec spec;
    spec.sessionId     = kSessionId;
    spec.name          = "Loot Zoner";
    CharacterCore core = bahamut::test::MakeTestCharacter(spec);
    LootPackage(core).items.push_back(fixtures::MakeInventoryItem(0U, kFirstCofferItem, 1U));
    LootPackage(core).items.push_back(fixtures::MakeInventoryItem(0U, kSecondCofferItem, 1U));
    app.RegisterCharacter(std::move(core));
    TestPlayer player(app, kSessionId);
    REQUIRE(player.Login().succeeded);
    auto* session = app.Runtime().Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    REQUIRE(LootCount(*session->character) == 2U);
    // The removals keep their item_instances rows, so the fixture must know the ids first.
    app.TrackRuntimeItemIdsForCleanup(kSessionId);

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface(MakeLootHolder(kInterfaceSessionId, "Loot Interface Anchor", 0U, kSecondCofferItem));
    ArmLostRemovalSaveReply(dbInterface, applied);
    const auto packet = BuildZoneInCompletePacket(kSessionId, 0U, 0xFFFFFFFFU);
    REQUIRE(packet.has_value());
    REQUIRE(fixtures::ProcessClientSubPacket(app.Runtime(), *packet).Succeeded());
    auto& runtime = app.Runtime();
    session       = runtime.Sessions().GetSession(kSessionId);
    REQUIRE((session && session->character));
    CHECK(session->airshipInventoryStatus == AirshipInventoryStatus::CacheResyncRequired);
    CHECK(SavedLoot(kSessionId).size() == (applied ? 0U : 2U));

    runtime.TickInventoryReload();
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

    // The client's zone-in settles the list before the next tick; only that route is under test.
    const auto packet = BuildZoneInCompletePacket(kSessionId, 0U, 0xFFFFFFFFU);
    REQUIRE(packet.has_value());
    static_cast<void>(fixtures::ProcessClientSubPacket(runtime, *packet));
    CHECK(LiveLoot(fixture.app, kSessionId).empty());

    runtime.TickLootList(past);
    runtime.RetryNormalLoot();
    runtime.TickLootList(past);
    // A saved removal is awarded once, and a rolled-back one moves to the bag at zone-in.
    const auto loaded = LoadCharacterCore(kSessionId);
    REQUIRE(loaded.Succeeded());
    const auto* live = runtime.Sessions().GetSession(kSessionId);
    REQUIRE((live && live->character));
    const auto requireOutcome = [](const CharacterCore& core)
    {
        CHECK(HeldOutsideLoot(core, kFirstCofferItem) == 1U);
        CHECK(HeldOutsideLoot(core, kSecondCofferItem) == 1U);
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

TEST_CASE("Party coffer lists each item with one drawn member once", "[map][loot][inventory][database][loot-list]")
{
    TransferFixture fixture(bahamut::test::ProductionMapStaticData(), 0U, kSecondCofferItem);
    fixture.Party({ kSessionId, kRecipientSessionId });
    auto& runtime = fixture.app.Runtime();
    REQUIRE(runtime.Social().ProcessPartySync(fixture.parties.front()).Succeeded());
    std::vector<std::size_t> counts;
    runtime.SetLootListRecipientDraw([&counts](std::size_t count)
                                     {
                                         counts.push_back(count);
                                         return std::min<std::size_t>(counts.size() - 1U, count - 1U);
                                     });
    fixture.DrainBoth();

    const auto opened = fixture.TalkToCoffer();
    INFO(opened.errorName);
    REQUIRE(opened.succeeded);
    // The header actor of every 25033 a member received.
    const auto winners = [](const auto& sends, std::vector<std::uint32_t>& out)
    {
        for (const auto& send : sends)
        {
            const auto view = bahamut::test::ReadGameMessage(send);
            if (view && view->textId == 25033U)
            {
                out.push_back(static_cast<std::uint32_t>(send.payload[0] | (send.payload[1] << 8) | (send.payload[2] << 16) | (send.payload[3] << 24)));
            }
        }
    };
    std::vector<std::uint32_t> heardBySender;
    std::vector<std::uint32_t> heardByRecipient;
    winners(opened.clientSends, heardBySender);
    winners(runtime.ProcessDrainPendingSends(kSessionId).clientSends, heardBySender);
    winners(runtime.ProcessDrainPendingSends(kRecipientSessionId).clientSends, heardByRecipient);
    const std::vector<std::uint32_t> expected{ kSessionId, kRecipientSessionId };
    CHECK(heardBySender == expected);
    CHECK(heardByRecipient == expected);
    CHECK(counts == std::vector<std::size_t>{ 2U, 2U });

    const auto senderList    = SavedLoot(kSessionId);
    const auto recipientList = SavedLoot(kRecipientSessionId);
    REQUIRE(senderList.size() == 1U);
    CHECK(senderList[0].itemId == kFirstCofferItem);
    REQUIRE(recipientList.size() == 1U);
    CHECK(recipientList[0].itemId == kSecondCofferItem);
    CHECK(runtime.PendingLootListCount() == 2U);
    fixture.app.TrackRuntimeItemIdsForCleanup(kSessionId);
    fixture.app.TrackRuntimeItemIdsForCleanup(kRecipientSessionId);

    const auto again = fixture.TalkToCoffer();
    INFO(again.errorName);
    CHECK(again.succeeded);
    runtime.RetryNormalLoot();
    CHECK(counts.size() == 2U);
    CHECK(SavedLoot(kSessionId).size() == 1U);
    CHECK(SavedLoot(kRecipientSessionId).size() == 1U);

    // The hold moves each item to its own winner and to nobody else.
    fixture.app.AdvanceMobTick(NowMillis() + kPastHoldMillis);
    const auto sender    = LoadCharacterCore(kSessionId);
    const auto recipient = LoadCharacterCore(kRecipientSessionId);
    REQUIRE((sender.Succeeded() && recipient.Succeeded()));
    CHECK(LootCount(*sender.character) == 0U);
    CHECK(LootCount(*recipient.character) == 0U);
    CHECK(HeldOutsideLoot(*sender.character, kFirstCofferItem) == 1U);
    CHECK(HeldOutsideLoot(*sender.character, kSecondCofferItem) == 0U);
    CHECK(HeldOutsideLoot(*recipient.character, kSecondCofferItem) == 1U);
    CHECK(HeldOutsideLoot(*recipient.character, kFirstCofferItem) == 0U);
}
