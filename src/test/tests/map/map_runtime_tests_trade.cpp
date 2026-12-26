#include "common/db/fake_database.h"
#include "harness/require.h"
#include "harness/starter_actions.h"
#include "harness/test_game_messages.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "map/map_runtime_internal.h"
#include "map/map_runtime_inventory.h"
#include "map/map_runtime_movement.h"
#include "map_runtime_tests_common.h"
#include "protocol/game/s2c/0x0130_run_event_function.h"

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <initializer_list>
#include <limits>
#include <span>
#include <tuple>

// The helpers defined in this file are used by this domain only, so they
// carry internal linkage; anything a second domain needs lives in
// map_runtime_tests_common.h instead of being copied here.

static void StartHydratedSession(
    std::vector<bahamut::test::TestChar>& characterFixtures,
    bahamut::map::MapRuntime&             runtime,
    std::uint32_t                         actorId,
    std::string_view                      name)
{
    const auto existing = std::find_if(
        characterFixtures.begin(),
        characterFixtures.end(),
        [actorId](const bahamut::test::TestChar& fixture)
        {
            return fixture.CharacterId() == actorId;
        });
    if (existing == characterFixtures.end())
    {
        bahamut::map::CharacterCore character = characterFixtures.front().Character();
        character.id                          = actorId;
        characterFixtures.push_back(
            bahamut::test::TestChar::Create(std::move(character)));
    }

    bahamut::map::MapRuntimeResult result =
        runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ actorId, true });
    bahamut::map::MapSession* session = runtime.Sessions().GetSession(actorId);
    BAHAMUT_REQUIRE((result.Succeeded() && session != nullptr && session->character.has_value()), "trade setup should hydrate map session");

    session->character->id   = actorId;
    session->character->name = std::string(name);
}

// Applies the COMMIT and reports its reply lost, so the save outcome is unknown.
class LostCommitDatabase final : public bahamut::db::Database
{
public:
    explicit LostCommitDatabase(bahamut::db::Database& production)
    : production_(production)
    {
    }

    std::unique_ptr<bahamut::db::ResultSet> Execute(const std::string& sql, const std::vector<bahamut::db::BoundValue>& params) override
    {
        auto actual = production_.Execute(sql, params);
        if (sql == "COMMIT" && actual)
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
    bahamut::db::Database& production_;
};

// Every line a trader can read when a trade ends.
template <typename Sends>
static std::size_t CountTradeEndTexts(const Sends& sends)
{
    std::size_t count = 0;
    for (const std::uint16_t textId : { std::uint16_t{ 25039 }, std::uint16_t{ 25040 }, std::uint16_t{ 25041 }, std::uint16_t{ 25102 } })
    {
        count += bahamut::test::CountGameMessages(sends, textId);
    }
    return count;
}

template <typename Sends>
static void CheckOnlyTradeEndText(const Sends& sends, std::uint16_t textId)
{
    INFO("trade text " << textId);
    CHECK(bahamut::test::CountGameMessages(sends, textId) == 1);
    CHECK(CountTradeEndTexts(sends) == 1);
}

static std::uint32_t CurrencyQuantity(const bahamut::map::MapSession* session)
{
    if (session == nullptr || !session->character.has_value())
    {
        return 0;
    }
    for (const bahamut::map::CharacterItemPackage& package : session->character->itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals &&
            !package.items.empty())
        {
            return package.items.front().quantity;
        }
    }
    return 0;
}

struct TradeSourceRow
{
    std::uint16_t slot;
    std::uint64_t id;
    std::uint32_t stack;
    std::uint32_t offered;
};

static void CheckTradeSourceRows(
    std::span<const bahamut::protocol::SubPacket> sends,
    std::uint32_t                                 actorId,
    std::initializer_list<TradeSourceRow>         expected)
{
    using bahamut::protocol::MapServerOpcode;
    REQUIRE(sends.size() >= 5);
    REQUIRE(HasOpcode(sends[0], MapServerOpcode::InventoryBeginChange));
    CHECK(sends[0].payload.at(0) == 0);
    REQUIRE(HasOpcode(sends[1], MapServerOpcode::InventorySetBegin));
    CHECK(ReadUInt16At(sends[1].payload, 6) == bahamut::map::kCharacterItemPackageNormal);
    REQUIRE(HasOpcode(sends[2], expected.size() == 1 ? MapServerOpcode::InventoryListX01 : MapServerOpcode::InventoryListX08));
    CHECK(sends[2].header.sourceId == actorId);
    if (expected.size() != 1)
    {
        REQUIRE(ReadUInt32At(sends[2].payload, 0x380) == expected.size());
    }
    std::size_t offset = 0;
    for (const auto& row : expected)
    {
        CHECK(ReadUInt64At(sends[2].payload, offset) == row.id);
        CHECK(ReadUInt32At(sends[2].payload, offset + 0x08) == row.stack);
        CHECK(ReadUInt16At(sends[2].payload, offset + 0x10) == row.slot);
        CHECK(ReadUInt32At(sends[2].payload, offset + 0x1C) == row.offered);
        offset += bahamut::protocol::map::kInventoryItemRecordSize;
    }
    CHECK(HasOpcode(sends[3], MapServerOpcode::InventorySetEnd));
    CHECK(HasOpcode(sends[4], MapServerOpcode::InventoryEndChange));
}

TEST_CASE("Map runtime starts trade transaction", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    bahamut::map::EventRuntimeResult result =
        runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    std::optional<bahamut::map::MapTradeTransactionState> hostTrade =
        runtime.Inventory().GetTradeTransaction(0x100);
    std::optional<bahamut::map::MapTradeTransactionState> otherTrade =
        runtime.Inventory().GetTradeTransaction(0x200);

    BAHAMUT_REQUIRE(result.Succeeded(), "trade start should succeed");
    BAHAMUT_REQUIRE((runtime.Inventory().IsTrading(0x100) && runtime.Inventory().IsTrading(0x200)), "trade start should mark both sessions trading");
    BAHAMUT_REQUIRE((hostTrade.has_value() && otherTrade.has_value()), "trade start should store both transaction states");
    BAHAMUT_REQUIRE((hostTrade->relationGroupId == 0x8000000000000042ULL && otherTrade->relationGroupId == 0x8000000000000042ULL), "trade transaction should preserve relation group id");
    BAHAMUT_REQUIRE((hostTrade->hostActorId == 0x100 && hostTrade->otherActorId == 0x200), "host transaction should preserve relation participants");
    BAHAMUT_REQUIRE((otherTrade->hostActorId == 0x100 && otherTrade->otherActorId == 0x200), "other transaction should preserve relation participants");
    BAHAMUT_REQUIRE((runtime.Inventory().GetTradePartner(0x100) == std::optional<std::uint32_t>{ 0x200 } && runtime.Inventory().GetTradePartner(0x200) == std::optional<std::uint32_t>{ 0x100 }), "trade transaction should expose opposite trader");
    BAHAMUT_REQUIRE((!runtime.Inventory().IsTradeAccepted(0x100) && !runtime.Inventory().IsTradeAccepted(0x200)), "trade transaction should start unaccepted");
    BAHAMUT_REQUIRE((hostTrade->offeringPackage.packageId == bahamut::map::kTradeOfferingPackageId && hostTrade->offeringPackage.capacity == bahamut::map::kTradeOfferingPackageCapacity), "trade offering package should use package code and capacity");
}

TEST_CASE("Map runtime accepts trade per player", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    bahamut::map::EventRuntimeResult                      acceptHost  = runtime.Inventory().AcceptTrade(0x100, true);
    bahamut::map::EventRuntimeResult                      reeditHost  = runtime.Inventory().AcceptTrade(0x100, false);
    bahamut::map::EventRuntimeResult                      acceptOther = runtime.Inventory().AcceptTrade(0x200, true);
    std::optional<bahamut::map::MapTradeTransactionState> hostTrade =
        runtime.Inventory().GetTradeTransaction(0x100);
    std::optional<bahamut::map::MapTradeTransactionState> otherTrade =
        runtime.Inventory().GetTradeTransaction(0x200);

    BAHAMUT_REQUIRE((acceptHost.Succeeded() && reeditHost.Succeeded() && acceptOther.Succeeded()), "trade accept and reedit should succeed");
    BAHAMUT_REQUIRE(!runtime.Inventory().IsTradeAccepted(0x100), "reedit should clear only selected player's accepted flag");
    BAHAMUT_REQUIRE(runtime.Inventory().IsTradeAccepted(0x200), "other trader accepted flag should remain independent");
    BAHAMUT_REQUIRE((hostTrade.has_value() && hostTrade->otherTraderAccepted), "host trade should mirror the other trader accepted flag");
    BAHAMUT_REQUIRE((otherTrade.has_value() && !otherTrade->otherTraderAccepted), "other trade should mirror host reedit state");
}

TEST_CASE("Map runtime finishes trade transaction", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AcceptTrade(0x200, true);
    bahamut::map::EventRuntimeResult                      finishHost = runtime.Inventory().CloseTradeTransaction(0x100);
    std::optional<bahamut::map::MapTradeTransactionState> otherTrade =
        runtime.Inventory().GetTradeTransaction(0x200);

    BAHAMUT_REQUIRE(finishHost.Succeeded(), "trade finish should succeed");
    BAHAMUT_REQUIRE(finishHost.clientSends.size() == 5, "trade finish should send local offering package cleanup and the cancel text");
    CheckOnlyTradeEndText(finishHost.clientSends, 25041);
    CheckOnlyTradeEndText(runtime.DrainPendingSessionSends(0x200), 25040);
    BAHAMUT_REQUIRE(HasOpcode(finishHost.clientSends[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "trade finish should begin local offering cleanup");
    BAHAMUT_REQUIRE(HasOpcode(finishHost.clientSends[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "trade finish should begin local trade package cleanup");
    BAHAMUT_REQUIRE(ReadUInt16At(finishHost.clientSends[1].payload, 6) == bahamut::map::kTradeOfferingPackageId, "trade finish should cleanup trade package");
    BAHAMUT_REQUIRE(HasOpcode(finishHost.clientSends[2], bahamut::protocol::MapServerOpcode::InventorySetEnd), "trade finish should end local trade package cleanup");
    BAHAMUT_REQUIRE(HasOpcode(finishHost.clientSends[3], bahamut::protocol::MapServerOpcode::InventoryEndChange), "trade finish should end local offering cleanup");
    BAHAMUT_REQUIRE(!runtime.Inventory().IsTrading(0x100), "trade finish should clear selected player's active transaction");
    BAHAMUT_REQUIRE(!runtime.Inventory().IsTradeAccepted(0x100), "trade finish should clear selected player's accepted flag");
    BAHAMUT_REQUIRE(!runtime.Inventory().GetTradePartner(0x100).has_value(), "trade finish should clear selected player's other trader");
    BAHAMUT_REQUIRE(!runtime.Inventory().GetTradeTransaction(0x100).has_value(), "trade finish should clear selected player's offering package state");
    BAHAMUT_REQUIRE(runtime.Inventory().IsTrading(0x200), "trade finish should not clear the other player until its script finishes");
    BAHAMUT_REQUIRE(!runtime.Inventory().IsTradeAccepted(0x200), "trade finish should invalidate the other player's accepted flag");
    BAHAMUT_REQUIRE((otherTrade.has_value() && !otherTrade->otherTraderIsTrading), "trade finish should mirror inactive selected trader to the other player");
    BAHAMUT_REQUIRE((otherTrade.has_value() && !otherTrade->otherTraderAccepted), "trade finish should mirror cleared accepted flag to the other player");
}

TEST_CASE("Map runtime completes accepted trade exactly once", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    (void)runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);

    const bahamut::map::EventRuntimeResult complete  = runtime.Inventory().CloseTradeTransaction(0x100);
    const bahamut::map::EventRuntimeResult duplicate = runtime.Inventory().CloseTradeTransaction(0x200);
    const bahamut::map::MapSession*        host      = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession*        guest     = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE(complete.Succeeded(), "accepted trade should complete");
    BAHAMUT_REQUIRE((duplicate.Succeeded() && duplicate.clientSends.empty()), "accepted trade duplicate completion should be an idempotent no-op");
    BAHAMUT_REQUIRE((host != nullptr && guest != nullptr && host->character.has_value() && guest->character.has_value()), "completed trade should retain both characters");

    const auto HasItem = [](const bahamut::map::CharacterCore& character, std::uint32_t itemId, std::uint32_t quantity)
    {
        for (const bahamut::map::CharacterItemPackage& package : character.itemPackages)
        {
            if (package.packageId != bahamut::map::kCharacterItemPackageNormal)
            {
                continue;
            }
            for (const bahamut::map::CharacterInventoryItem& item : package.items)
            {
                if (item.itemId == itemId && item.quantity == quantity)
                {
                    return true;
                }
            }
        }
        return false;
    };

    // The completion text sits between the inventory moves and the trailing
    // empty offer package for each trader.
    const auto completionTextBeforeEmptyOffer =
        [](const std::vector<bahamut::protocol::SubPacket>& sends)
    {
        if (sends.size() < 5)
        {
            return false;
        }
        const bahamut::protocol::SubPacket& text = sends[sends.size() - 5];
        const auto                          view = bahamut::test::ReadGameMessage(text);
        return view.has_value() && view->textId == 25039 &&
               HasOpcode(sends[sends.size() - 4], bahamut::protocol::MapServerOpcode::InventoryBeginChange) &&
               HasOpcode(sends.back(), bahamut::protocol::MapServerOpcode::InventoryEndChange);
    };
    const bahamut::map::MapRuntimeResult guestDrain = runtime.ProcessDrainPendingSends(0x200);

    BAHAMUT_REQUIRE(HasItem(*host->character, 6002, 2), "accepted trade should merge guest item into host stack");
    BAHAMUT_REQUIRE(HasItem(*guest->character, 6001, 3), "accepted trade should merge host item into guest stack");
    BAHAMUT_REQUIRE(guestDrain.clientSends.size() > 0, "accepted trade should queue guest inventory and tray updates");
    CheckTradeSourceRows(complete.clientSends, 0x100, { { 0, 5001, 1, 0 }, { 1, 5002, 2, 0 } });
    BAHAMUT_REQUIRE(completionTextBeforeEmptyOffer(complete.clientSends), "accepted trade should tell the host the trade is complete before the empty offer");
    CheckOnlyTradeEndText(complete.clientSends, 25039);
    CheckOnlyTradeEndText(guestDrain.clientSends, 25039);
    for (const std::uint32_t id : { 0x100U, 0x200U })
    {
        CHECK(CountTradeEndTexts(runtime.Inventory().CloseTradeTransaction(id).clientSends) == 0);
        CHECK(CountTradeEndTexts(runtime.Inventory().CancelTradeTransaction(id).clientSends) == 0);
        CHECK(CountTradeEndTexts(runtime.DrainPendingSessionSends(id)) == 0);
    }
    BAHAMUT_REQUIRE(completionTextBeforeEmptyOffer(guestDrain.clientSends), "accepted trade should tell the guest the trade is complete before the empty offer");
}

TEST_CASE("Map runtime cancel never completes an accepted trade", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    (void)runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);

    // Cancel is the server closing the trade, so neither trader reads "you cancel".
    static_cast<void>(runtime.DrainPendingSessionSends(0x100));
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));
    const bahamut::map::EventRuntimeResult cancelHost  = runtime.Inventory().CancelTradeTransaction(0x100);
    const bahamut::map::EventRuntimeResult cancelGuest = runtime.Inventory().CancelTradeTransaction(0x200);
    CheckOnlyTradeEndText(cancelHost.clientSends, 25040);
    CHECK(CountTradeEndTexts(cancelGuest.clientSends) == 0);
    CheckOnlyTradeEndText(runtime.DrainPendingSessionSends(0x200), 25040);
    CHECK(CountTradeEndTexts(runtime.DrainPendingSessionSends(0x100)) == 0);
    const bahamut::map::MapSession* host  = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession* guest = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((cancelHost.Succeeded() && cancelGuest.Succeeded()), "trade cancellation should close both accepted transactions");
    BAHAMUT_REQUIRE((host != nullptr && guest != nullptr && host->character.has_value() && guest->character.has_value()), "trade cancellation should retain both characters");

    const auto HasItem = [](const bahamut::map::CharacterCore& character, std::uint32_t itemId, std::uint32_t quantity)
    {
        for (const bahamut::map::CharacterItemPackage& package : character.itemPackages)
        {
            if (package.packageId != bahamut::map::kCharacterItemPackageNormal)
            {
                continue;
            }
            for (const bahamut::map::CharacterInventoryItem& item : package.items)
            {
                if (item.itemId == itemId && item.quantity == quantity)
                {
                    return true;
                }
            }
        }
        return false;
    };

    BAHAMUT_REQUIRE((!runtime.Inventory().IsTrading(0x100) && !runtime.Inventory().IsTrading(0x200)), "trade cancellation should clear both transactions");
    BAHAMUT_REQUIRE((HasItem(*host->character, 6001, 2) && HasItem(*host->character, 6002, 1)), "trade cancellation should preserve the host inventory");
    BAHAMUT_REQUIRE((HasItem(*guest->character, 6001, 2) && HasItem(*guest->character, 6002, 1)), "trade cancellation should preserve the guest inventory");
}

TEST_CASE("Map runtime trade completion failure unwinds both peers", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    bahamut::map::MapSession* host  = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* guest = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((host != nullptr && guest != nullptr && host->character.has_value() && guest->character.has_value()), "trade failure setup should hydrate both characters");
    bahamut::map::CharacterItemPackage* guestNormal = nullptr;
    for (bahamut::map::CharacterItemPackage& package : guest->character->itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            guestNormal = &package;
            break;
        }
    }
    const std::optional<std::uint16_t> normalCapacity =
        bahamut::map::GetCharacterItemPackageCapacity(bahamut::map::kCharacterItemPackageNormal);
    BAHAMUT_REQUIRE((guestNormal != nullptr && normalCapacity.has_value()), "trade failure setup should find guest normal capacity");
    guestNormal->items.resize(*normalCapacity);
    for (std::size_t index = 0; index < guestNormal->items.size(); ++index)
    {
        guestNormal->items[index].serverItemId = (0x200ULL << 32) + index + 1;
        guestNormal->items[index].itemId       = 700000 + static_cast<std::uint32_t>(index);
        guestNormal->items[index].quantity     = 1;
        guestNormal->items[index].quality      = 1;
    }
    guestNormal->items[1].serverItemId = 5002;
    guestNormal->items[1].itemId       = 6002;
    guestNormal->items[1].quantity     = 2;
    const std::vector<bahamut::map::CharacterInventoryItem> hostBefore =
        host->character->itemPackages[0].items;
    const std::vector<bahamut::map::CharacterInventoryItem> guestBefore = guestNormal->items;

    host->currentEventOwner  = 0xA0F055F9;
    host->currentEventName   = "commandContent";
    guest->currentEventOwner = 0xA0F055F9;
    guest->currentEventName  = "commandContent";

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    (void)runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);

    const bahamut::map::EventRuntimeResult finish      = runtime.Inventory().CloseTradeTransaction(0x100);
    const bahamut::map::MapRuntimeResult   peerCleanup = runtime.ProcessDrainPendingSends(0x200);
    const bahamut::map::EventRuntimeResult peerFinish  = runtime.Inventory().CloseTradeTransaction(0x200);
    const bahamut::map::EventRuntimeResult hostEnd     = runtime.EndCurrentEvent(0x100);
    const bahamut::map::EventRuntimeResult guestEnd    = runtime.EndCurrentEvent(0x200);

    const auto SameItems = [](const std::vector<bahamut::map::CharacterInventoryItem>& left,
                              const std::vector<bahamut::map::CharacterInventoryItem>& right)
    {
        return left.size() == right.size() && std::equal(
                                                  left.begin(),
                                                  left.end(),
                                                  right.begin(),
                                                  [](const bahamut::map::CharacterInventoryItem& lhs,
                                                     const bahamut::map::CharacterInventoryItem& rhs)
                                                  {
                                                      return lhs.serverItemId == rhs.serverItemId &&
                                                             lhs.itemId == rhs.itemId &&
                                                             lhs.quantity == rhs.quantity &&
                                                             lhs.quality == rhs.quality;
                                                  });
    };

    BAHAMUT_REQUIRE((!finish.Succeeded() && finish.error == bahamut::map::EventRuntimeError::InventoryFull), "trade completion failure should preserve the inventory-full error");
    BAHAMUT_REQUIRE((!runtime.Inventory().IsTrading(0x100) && !runtime.Inventory().IsTrading(0x200)), "trade completion failure should reset both active transactions");
    BAHAMUT_REQUIRE((host != nullptr && host->character.has_value() && guest->character.has_value() && SameItems(host->character->itemPackages[0].items, hostBefore) && SameItems(guestNormal->items, guestBefore)), "trade completion failure should move zero items");
    REQUIRE(CountOpcode(finish.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 2);
    CheckTradeSourceRows(finish.clientSends, 0x100, { { 0, 5001, 2, 0 } });
    REQUIRE(HasOpcode(finish.clientSends[6], bahamut::protocol::MapServerOpcode::InventorySetBegin));
    CHECK(ReadUInt16At(finish.clientSends[6].payload, 6) == bahamut::map::kTradeOfferingPackageId);
    BAHAMUT_REQUIRE(ContainsOpcode(peerCleanup, bahamut::protocol::MapServerOpcode::InventoryBeginChange), "trade completion failure should queue peer tray cleanup");
    // The guest's bag is full, so only the guest reads that the item cannot be received.
    CheckOnlyTradeEndText(finish.clientSends, 25040);
    CheckOnlyTradeEndText(peerCleanup.clientSends, 25102);
    CHECK_FALSE(ContainsOpcode(finish, bahamut::protocol::MapServerOpcode::SendMessage));
    CHECK_FALSE(ContainsOpcode(peerCleanup, bahamut::protocol::MapServerOpcode::SendMessage));
    BAHAMUT_REQUIRE((peerFinish.Succeeded() && peerFinish.clientSends.empty()), "trade completion failure should leave the peer CloseTradeTransaction call as a no-op");
    BAHAMUT_REQUIRE((hostEnd.Succeeded() && guestEnd.Succeeded() && host->currentEventName.empty() && guest->currentEventName.empty()), "trade completion failure should let both clients end their events");
}

void TestRuntimeTradeUsesDistinctItemIdNamespaces()
{
    bahamut::map::CharacterCore hostCharacter  = MakeCharacterWithTwoNormalItems();
    bahamut::map::CharacterCore guestCharacter = MakeCharacterWithTwoNormalItems();
    guestCharacter.id                          = 0x200;
    for (bahamut::map::CharacterItemPackage& package : hostCharacter.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items.resize(1);
            package.items.front().modifiers =
                bahamut::map::CharacterItemModifiers{ .durability = 111 };
        }
    }
    for (bahamut::map::CharacterItemPackage& package : guestCharacter.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items.erase(package.items.begin());
            package.items.front().serverItemId = (0x200ULL << 32) + 2;
            package.items.front().modifiers =
                bahamut::map::CharacterItemModifiers{ .durability = 0 };
        }
    }

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(hostCharacter)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(guestCharacter)));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    bahamut::map::MapSession* host  = runtime.Sessions().GetSession(0x100);
    bahamut::map::MapSession* guest = runtime.Sessions().GetSession(0x200);
    REQUIRE(!(host == nullptr || guest == nullptr || !host->character.has_value() || !guest->character.has_value()));
    const auto hostItemIdFloor  = host->character->nextGeneratedServerItemIdFloor;
    const auto guestItemIdFloor = guest->character->nextGeneratedServerItemIdFloor;
    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    (void)runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);

    const bahamut::map::EventRuntimeResult complete = runtime.Inventory().CloseTradeTransaction(0x100);
    const auto                             FindItem = [](const bahamut::map::CharacterCore& character, std::uint32_t itemId)
        -> const bahamut::map::CharacterInventoryItem*
    {
        for (const bahamut::map::CharacterItemPackage& package : character.itemPackages)
        {
            if (package.packageId != bahamut::map::kCharacterItemPackageNormal)
            {
                continue;
            }
            const auto found = std::find_if(
                package.items.begin(), package.items.end(), [itemId](const bahamut::map::CharacterInventoryItem& item)
                {
                    return item.itemId == itemId;
                });
            if (found != package.items.end())
            {
                return &*found;
            }
        }
        return nullptr;
    };
    const bahamut::map::CharacterInventoryItem* hostReceived  = FindItem(*host->character, 6002);
    const bahamut::map::CharacterInventoryItem* guestReceived = FindItem(*guest->character, 6001);

    BAHAMUT_REQUIRE(complete.Succeeded(), "two-sided trade should complete");
    BAHAMUT_REQUIRE((hostReceived != nullptr && guestReceived != nullptr), "two-sided trade should create both received rows");
    BAHAMUT_REQUIRE(hostReceived->serverItemId == hostItemIdFloor, "host received row should use the host item-id namespace");
    BAHAMUT_REQUIRE(guestReceived->serverItemId == guestItemIdFloor, "guest received row should use the guest item-id namespace");
    BAHAMUT_REQUIRE(((hostReceived->serverItemId >> 32) == 0x100 && (guestReceived->serverItemId >> 32) == 0x200), "trade should retain each character item-id namespace");
    BAHAMUT_REQUIRE(hostReceived->serverItemId != guestReceived->serverItemId, "two-sided trade should allocate distinct server item ids");
    BAHAMUT_REQUIRE((hostReceived->modifiers.has_value() && hostReceived->modifiers->durability == 0), "two-sided trade should preserve explicitly broken condition");
    BAHAMUT_REQUIRE((guestReceived->modifiers.has_value() && guestReceived->modifiers->durability == 111), "two-sided trade should preserve worn condition");
}

TEST_CASE("Trade unique item conflict names the trader who cannot receive", "[map][trade][map-runtime-trade]")
{
    for (const std::uint32_t receiver : { 0x100U, 0x200U })
    {
        INFO(receiver);
        const std::uint32_t                  giver = receiver == 0x100U ? 0x200U : 0x100U;
        std::vector<bahamut::test::TestChar> characterFixtures;
        characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
        FakeMapLuaRuntime luaRuntime;
        luaRuntime.itemData                         = bahamut::map::MapLuaItemEntry{ .itemId = 6002, .maxStack = 1, .isRare = true };
        bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
        bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
        StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
        StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");
        REQUIRE(runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(giver, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
        static_cast<void>(runtime.DrainPendingSessionSends(0x200));

        const auto finish = runtime.Inventory().CloseTradeTransaction(0x100);
        CHECK(finish.error == bahamut::map::EventRuntimeError::AlreadyHasUnique);
        CheckOnlyTradeEndText(finish.clientSends, receiver == 0x100U ? 25102 : 25040);
        CheckOnlyTradeEndText(runtime.DrainPendingSessionSends(0x200), receiver == 0x200U ? 25102 : 25040);
    }
}

TEST_CASE("Trade names both traders when neither can receive", "[map][trade][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.itemData = bahamut::map::MapLuaItemEntry{ .itemId = 6002, .maxStack = 1, .isRare = true };
    luaRuntime.itemDataEntries.push_back(bahamut::map::MapLuaItemEntry{ .itemId = 6001, .maxStack = 1, .isRare = true });
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);
    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");
    REQUIRE(runtime.Inventory().StartTradeTransaction(0x8000000000000043ULL, 0x100, 0x200).Succeeded());
    REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
    REQUIRE(runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    const auto finish = runtime.Inventory().CloseTradeTransaction(0x100);
    CHECK_FALSE(finish.Succeeded());
    CheckOnlyTradeEndText(finish.clientSends, 25102);
    CheckOnlyTradeEndText(runtime.DrainPendingSessionSends(0x200), 25102);
}

TEST_CASE("Trade with an unknown save outcome reports no result", "[map][trade][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);
    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");
    REQUIRE(runtime.Inventory().StartTradeTransaction(0x8000000000000044ULL, 0x100, 0x200).Succeeded());
    REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));

    LostCommitDatabase                          backend(bahamut::db::GetDatabase());
    bahamut::db::testing::ScopedDatabaseInstall installed(&backend);
    const auto                                  finish = runtime.Inventory().CloseTradeTransaction(0x100);

    CHECK(finish.error == bahamut::map::EventRuntimeError::CharacterRepositoryFailed);
    CHECK(CountTradeEndTexts(finish.clientSends) == 0);
    CHECK(CountTradeEndTexts(runtime.DrainPendingSessionSends(0x200)) == 0);
    CHECK_FALSE(runtime.Sessions().GetSession(0x100)->activeTradeTransaction.has_value());
    CHECK_FALSE(runtime.Sessions().GetSession(0x200)->activeTradeTransaction.has_value());
}

TEST_CASE("Map runtime trade uses distinct item id namespaces", "[map][map-runtime-trade]")
{
    TestRuntimeTradeUsesDistinctItemIdNamespaces();
}

TEST_CASE("Map runtime trade moves complete stack identity and modifiers", "[map][map-runtime-trade]")
{
    bahamut::map::CharacterCore hostCharacter  = MakeCharacterWithTwoNormalItems();
    bahamut::map::CharacterCore guestCharacter = MakeCharacter();
    guestCharacter.id                          = 0x200;
    for (bahamut::map::CharacterItemPackage& package : hostCharacter.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items[0].modifiers = bahamut::map::CharacterItemModifiers{ .durability = 777 };
            break;
        }
    }

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(hostCharacter)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(guestCharacter)));
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.itemData = bahamut::map::MapLuaItemEntry{
        .itemId   = 6001,
        .maxStack = 1,
    };
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    bahamut::map::MapSession* guest = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((guest != nullptr && guest->character.has_value()), "full-stack trade setup should hydrate the guest");
    for (bahamut::map::CharacterItemPackage& package : guest->character->itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items.clear();
            break;
        }
    }

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 2);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);
    const bahamut::map::EventRuntimeResult complete = runtime.Inventory().CloseTradeTransaction(0x100);

    const bahamut::map::MapSession* host              = runtime.Sessions().GetSession(0x100);
    guest                                             = runtime.Sessions().GetSession(0x200);
    const bahamut::map::CharacterInventoryItem* moved = nullptr;
    if (guest != nullptr && guest->character.has_value())
    {
        for (const bahamut::map::CharacterItemPackage& package : guest->character->itemPackages)
        {
            if (package.packageId != bahamut::map::kCharacterItemPackageNormal)
            {
                continue;
            }
            const auto found = std::find_if(
                package.items.begin(),
                package.items.end(),
                [](const bahamut::map::CharacterInventoryItem& item)
                {
                    return item.itemId == 6001;
                });
            if (found != package.items.end())
            {
                moved = &*found;
            }
        }
    }

    bool hostStillOwnsSource = false;
    if (host != nullptr && host->character.has_value())
    {
        for (const bahamut::map::CharacterItemPackage& package : host->character->itemPackages)
        {
            for (const bahamut::map::CharacterInventoryItem& item : package.items)
            {
                hostStillOwnsSource = hostStillOwnsSource || item.serverItemId == 5001;
            }
        }
    }

    BAHAMUT_REQUIRE(complete.Succeeded(), "complete-stack trade should complete");
    BAHAMUT_REQUIRE((moved != nullptr && moved->serverItemId == 5001 && moved->quantity == 2 && moved->modifiers.has_value() && moved->modifiers->durability == 777), "complete-stack trade should move the persisted item identity and modifiers");
    BAHAMUT_REQUIRE(!hostStillOwnsSource, "complete-stack trade should detach the source from the offering owner");
}

TEST_CASE("Map runtime trade refuses worn gear until it is repaired", "[map][map-runtime-trade]")
{
    // Slot 0 is worn, bonded gear. Slot 1 is its single repair material.
    bahamut::map::CharacterCore hostCharacter  = MakeCharacterWithTwoNormalItems();
    bahamut::map::CharacterCore guestCharacter = MakeCharacter();
    guestCharacter.id                          = 0x200;
    for (bahamut::map::CharacterItemPackage& package : hostCharacter.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items[0].quantity  = 1;
            package.items[0].modifiers = bahamut::map::CharacterItemModifiers{
                .durability  = 100,
                .mainQuality = 3,
                .spiritbind  = 4321,
                .materia     = { 0x0203, 0, 0, 0, 0 },
            };
            break;
        }
    }

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(hostCharacter)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(guestCharacter)));
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.itemData                         = bahamut::map::MapLuaItemEntry{ .itemId = 6001, .maxStack = 1 };
    luaRuntime.itemData->durability             = 500;
    luaRuntime.itemData->isRepairable           = true;
    luaRuntime.itemData->repairItem             = 6002;
    luaRuntime.itemData->repairItemQuantity     = 1;
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    bahamut::map::MapSession* guest = runtime.Sessions().GetSession(0x200);
    REQUIRE((guest != nullptr && guest->character.has_value()));
    for (bahamut::map::CharacterItemPackage& package : guest->character->itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items.clear();
            break;
        }
    }

    REQUIRE(runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200).Succeeded());
    static_cast<void>(runtime.ProcessDrainPendingSends(0x200));
    const bahamut::map::EventRuntimeResult refused =
        runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    REQUIRE(refused.Succeeded());
    CHECK(refused.clientSends.size() == 1);
    CHECK(bahamut::test::CountGameMessages(refused.clientSends, 25199) == 1);
    CHECK_FALSE(runtime.Inventory().GetTradeTransaction(0x100)->offeringPackage.slots[0].has_value());
    CHECK(runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
    const bahamut::map::EventRuntimeResult repair =
        runtime.Inventory().ItemPackageRepairItem(0x100, 0x100, bahamut::map::kCharacterItemPackageNormal, 0);
    REQUIRE(repair.Succeeded());
    const auto repairedRow = FindOpcodeIndex(repair.clientSends, bahamut::protocol::MapServerOpcode::InventoryListX01);
    REQUIRE(repairedRow.has_value());
    const auto& repairedPayload = repair.clientSends[*repairedRow].payload;
    CHECK(ReadUInt64At(repairedPayload, 0) == 5001);
    CHECK(ReadUInt32At(repairedPayload, 0x1C) == 0);
    REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
    REQUIRE(runtime.Inventory().GetTradeTransaction(0x100)->offeringPackage.slots[0].has_value());
    REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
    static_cast<void>(runtime.ProcessDrainPendingSends(0x200));

    const bahamut::map::EventRuntimeResult complete = runtime.Inventory().CloseTradeTransaction(0x100);
    REQUIRE(complete.Succeeded());
    const bahamut::map::MapRuntimeResult guestDrain = runtime.ProcessDrainPendingSends(0x200);

    guest = runtime.Sessions().GetSession(0x200);
    REQUIRE((guest != nullptr && guest->character.has_value()));
    const bahamut::map::CharacterItemPackage* guestNormal =
        FindCharacterItemPackage(*guest->character, bahamut::map::kCharacterItemPackageNormal);
    REQUIRE((guestNormal != nullptr && guestNormal->items.size() == 1));
    const bahamut::map::CharacterInventoryItem& received = guestNormal->items.front();
    REQUIRE((received.serverItemId == 5001 && received.modifiers.has_value()));
    CHECK(received.modifiers->durability == 500);
    CHECK(received.modifiers->spiritbind == 0);
    CHECK(received.modifiers->mainQuality == 3);
    CHECK(received.modifiers->materia[0] == 0x0203);

    // The first item record the recipient sees for the moved instance.
    std::optional<std::uint32_t> publishedDurability;
    std::optional<std::uint16_t> publishedSpiritbond;
    for (const bahamut::protocol::SubPacket& packet : guestDrain.clientSends)
    {
        std::size_t count = 0;
        if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryListX01))
        {
            count = 1;
        }
        else if (HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventoryListX08))
        {
            count = ReadUInt32At(packet.payload, 0x380);
        }
        for (std::size_t index = 0; index < count && !publishedDurability.has_value(); ++index)
        {
            const std::size_t base = index * bahamut::protocol::map::kInventoryItemRecordSize;
            if (ReadUInt64At(packet.payload, base) == 5001)
            {
                CHECK(ReadUInt32At(packet.payload, base + 0x1C) == 0);
                REQUIRE(packet.payload[base + 41] == 1);
                publishedDurability = ReadUInt32At(packet.payload, base + 42);
                publishedSpiritbond = ReadUInt16At(packet.payload, base + 0x4C);
            }
        }
        if (publishedDurability.has_value())
        {
            break;
        }
    }
    CHECK(publishedDurability == std::optional<std::uint32_t>{ 500 });
    CHECK(publishedSpiritbond == std::optional<std::uint16_t>{ 0 });

    const bahamut::map::CharacterLoadResult saved = bahamut::map::LoadCharacterCore(0x200);
    REQUIRE((saved.Succeeded() && saved.character.has_value()));
    const bahamut::map::CharacterItemPackage* savedNormal =
        FindCharacterItemPackage(*saved.character, bahamut::map::kCharacterItemPackageNormal);
    REQUIRE(savedNormal != nullptr);
    const auto savedItem = std::ranges::find(
        savedNormal->items,
        std::uint64_t{ 5001 },
        &bahamut::map::CharacterInventoryItem::serverItemId);
    REQUIRE((savedItem != savedNormal->items.end() && savedItem->modifiers.has_value()));
    CHECK(savedItem->modifiers->durability == 500);
    CHECK(savedItem->modifiers->spiritbind == 0);
    CHECK(savedItem->modifiers->mainQuality == 3);
    CHECK(savedItem->modifiers->materia[0] == 0x0203);
}

TEST_CASE("Gear damaged after being offered fails the trade with nothing moved", "[map][map-runtime-trade]")
{
    bahamut::map::CharacterCore hostCharacter = MakeCharacterWithTwoNormalItems();
    for (bahamut::map::CharacterItemPackage& package : hostCharacter.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
        {
            package.items[0].quantity  = 1;
            package.items[0].modifiers = bahamut::map::CharacterItemModifiers{ .durability = 500 };
        }
    }
    bahamut::map::CharacterCore guestCharacter = MakeCharacter();
    guestCharacter.id                          = 0x200;

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(hostCharacter)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(guestCharacter)));
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.itemData                         = bahamut::map::MapLuaItemEntry{ .itemId = 6001, .maxStack = 1 };
    luaRuntime.itemData->durability             = 500;
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    REQUIRE(runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200).Succeeded());
    REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
    REQUIRE(runtime.Inventory().GetTradeTransaction(0x100)->offeringPackage.slots[0].has_value());
    REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());

    auto* host = runtime.Sessions().GetSession(0x100);
    auto* bag  = FindCharacterItemPackage(*host->character, bahamut::map::kCharacterItemPackageNormal);
    REQUIRE((bag != nullptr && bag->items[0].modifiers.has_value()));
    bag->items[0].modifiers->durability = 499;

    const bahamut::map::EventRuntimeResult complete = runtime.Inventory().CloseTradeTransaction(0x100);

    CHECK(complete.error == bahamut::map::EventRuntimeError::DamagedItem);
    CheckOnlyTradeEndText(complete.clientSends, 25040);
    bag = FindCharacterItemPackage(*host->character, bahamut::map::kCharacterItemPackageNormal);
    REQUIRE(bag != nullptr);
    CHECK(std::ranges::find(bag->items, std::uint64_t{ 5001 }, &bahamut::map::CharacterInventoryItem::serverItemId) != bag->items.end());
    CHECK_FALSE(runtime.Inventory().IsTrading(0x100));
    CHECK_FALSE(runtime.Inventory().IsTrading(0x200));
}

TEST_CASE("Map runtime accepts mixed item and currency trade offer", "[map][map-runtime-trade]")
{
    bahamut::map::CharacterCore hostCharacter  = MakeCharacterWithTwoNormalItems();
    bahamut::map::CharacterCore guestCharacter = MakeCharacter();
    guestCharacter.id                          = 0x200;
    for (bahamut::map::CharacterItemPackage& package : hostCharacter.itemPackages)
    {
        if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
        {
            package.items.push_back({ 7001, 1000001, 100, 1 });
            break;
        }
    }

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(hostCharacter)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(guestCharacter)));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    const bahamut::map::EventRuntimeResult addItem =
        runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    const bahamut::map::EventRuntimeResult addGil =
        runtime.Inventory().AddTradeItem(0x100, 1, bahamut::map::kCharacterItemPackageCurrencyCrystals, 0, 100);
    const bahamut::map::EventRuntimeResult                      acceptHost  = runtime.Inventory().AcceptTrade(0x100, true);
    const bahamut::map::EventRuntimeResult                      acceptGuest = runtime.Inventory().AcceptTrade(0x200, true);
    const std::optional<bahamut::map::MapTradeTransactionState> hostTrade =
        runtime.Inventory().GetTradeTransaction(0x100);

    BAHAMUT_REQUIRE((addItem.Succeeded() && addGil.Succeeded()), "mixed item and currency trade offer should accept both source packages");
    BAHAMUT_REQUIRE((acceptHost.Succeeded() && acceptGuest.Succeeded() && runtime.Inventory().IsTradeAccepted(0x100) && runtime.Inventory().IsTradeAccepted(0x200)), "mixed item and currency trade offer should accept atomically");
    BAHAMUT_REQUIRE((hostTrade.has_value() && hostTrade->offeringPackage.slots[0].has_value() && hostTrade->offeringPackage.slots[1].has_value() && hostTrade->offeringPackage.slots[0]->sourcePackageId == bahamut::map::kCharacterItemPackageNormal && hostTrade->offeringPackage.slots[1]->sourcePackageId == bahamut::map::kCharacterItemPackageCurrencyCrystals), "mixed trade offer should preserve normal and currency package identities");
}

TEST_CASE("Map runtime trade rejects currency overflow atomically", "[map][map-runtime-trade]")
{
    constexpr std::uint32_t     maxQuantity    = 999999999u;
    bahamut::map::CharacterCore hostCharacter  = MakeCharacter();
    bahamut::map::CharacterCore guestCharacter = MakeCharacter();
    guestCharacter.id                          = 0x200;
    for (bahamut::map::CharacterCore* character : { &hostCharacter, &guestCharacter })
    {
        for (bahamut::map::CharacterItemPackage& package : character->itemPackages)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
            {
                package.items.push_back({ character == &hostCharacter ? 7001ULL : 8001ULL,
                                          1000001,
                                          maxQuantity - 10,
                                          1 });
                break;
            }
        }
    }

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(hostCharacter)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(guestCharacter)));
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.itemData = bahamut::map::MapLuaItemEntry{
        .itemId   = 1000001,
        .maxStack = maxQuantity,
    };
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageCurrencyCrystals, 0, 50);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);
    const bahamut::map::EventRuntimeResult complete = runtime.Inventory().CloseTradeTransaction(0x100);
    const bahamut::map::MapSession*        host     = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession*        guest    = runtime.Sessions().GetSession(0x200);

    BAHAMUT_REQUIRE((!complete.Succeeded() && complete.error == bahamut::map::EventRuntimeError::InventoryFull), "currency overflow should fail trade completion");
    BAHAMUT_REQUIRE((CurrencyQuantity(host) == maxQuantity - 10 && CurrencyQuantity(guest) == maxQuantity - 10), "currency overflow should leave both inventories unchanged");
    BAHAMUT_REQUIRE((!runtime.Inventory().IsTrading(0x100) && !runtime.Inventory().IsTrading(0x200)), "currency overflow should close both failed trade transactions");
    CheckOnlyTradeEndText(complete.clientSends, 25040);
    CheckOnlyTradeEndText(runtime.DrainPendingSessionSends(0x200), 25102);
}

TEST_CASE("Map runtime trade currency capacity includes outgoing offer", "[map][map-runtime-trade]")
{
    constexpr std::uint32_t     maxQuantity    = 999999999u;
    bahamut::map::CharacterCore hostCharacter  = MakeCharacter();
    bahamut::map::CharacterCore guestCharacter = MakeCharacter();
    guestCharacter.id                          = 0x200;
    for (bahamut::map::CharacterCore* character : { &hostCharacter, &guestCharacter })
    {
        for (bahamut::map::CharacterItemPackage& package : character->itemPackages)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
            {
                package.items.push_back({ character == &hostCharacter ? 7001ULL : 8001ULL,
                                          1000001,
                                          maxQuantity - 10,
                                          1 });
                break;
            }
        }
    }

    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(hostCharacter)));
    characterFixtures.push_back(bahamut::test::TestChar::Create(std::move(guestCharacter)));
    FakeMapLuaRuntime luaRuntime;
    luaRuntime.itemData = bahamut::map::MapLuaItemEntry{
        .itemId   = 1000001,
        .maxStack = maxQuantity,
    };
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageCurrencyCrystals, 0, 50);
    (void)runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageCurrencyCrystals, 0, 50);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);
    const bahamut::map::EventRuntimeResult complete = runtime.Inventory().CloseTradeTransaction(0x100);
    const bahamut::map::MapSession*        host     = runtime.Sessions().GetSession(0x100);
    const bahamut::map::MapSession*        guest    = runtime.Sessions().GetSession(0x200);

    BAHAMUT_REQUIRE(complete.Succeeded(), "two-sided currency trade should use post-offer balances");
    BAHAMUT_REQUIRE((CurrencyQuantity(host) == maxQuantity - 10 && CurrencyQuantity(guest) == maxQuantity - 10), "equal two-sided currency offers should preserve both balances");
    BAHAMUT_REQUIRE((!runtime.Inventory().IsTrading(0x100) && !runtime.Inventory().IsTrading(0x200)), "successful two-sided currency trade should close both transactions");
}

TEST_CASE("Map runtime accepted trade fails closed on disconnect", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    (void)runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);

    const bahamut::map::MapSession*                   guestBefore = runtime.Sessions().GetSession(0x200);
    std::vector<bahamut::map::CharacterInventoryItem> guestItemsBefore;
    if (guestBefore != nullptr && guestBefore->character.has_value())
    {
        for (const bahamut::map::CharacterItemPackage& package : guestBefore->character->itemPackages)
        {
            if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
            {
                guestItemsBefore = package.items;
                break;
            }
        }
    }

    const bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });
    const bahamut::map::EventRuntimeResult finishGuest = runtime.Inventory().CloseTradeTransaction(0x200);
    const bahamut::map::MapSession*        guest       = runtime.Sessions().GetSession(0x200);
    BAHAMUT_REQUIRE((endResult.Succeeded() && !runtime.Sessions().Contains(0x100)), "disconnect should remove the accepted trade participant");
    BAHAMUT_REQUIRE(finishGuest.Succeeded(), "surviving trade participant should close after disconnect");
    BAHAMUT_REQUIRE((guest != nullptr && guest->character.has_value()), "surviving trade participant should retain its character");

    for (const bahamut::map::CharacterItemPackage& package : guest->character->itemPackages)
    {
        if (package.packageId != bahamut::map::kCharacterItemPackageNormal)
        {
            continue;
        }
        const bool unchanged = package.items.size() == guestItemsBefore.size() &&
                               std::equal(
                                   package.items.begin(),
                                   package.items.end(),
                                   guestItemsBefore.begin(),
                                   [](const bahamut::map::CharacterInventoryItem& left,
                                      const bahamut::map::CharacterInventoryItem& right)
                                   {
                                       return left.serverItemId == right.serverItemId &&
                                              left.itemId == right.itemId &&
                                              left.quantity == right.quantity &&
                                              left.quality == right.quality;
                                   });
        BAHAMUT_REQUIRE(unchanged, "disconnect should leave the surviving player's inventory unchanged");
        return;
    }
    REQUIRE(false);
}

TEST_CASE("Map runtime session end marks other trade participant inactive", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);
    bahamut::map::MapRuntimeResult endResult =
        runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });
    std::optional<bahamut::map::MapTradeTransactionState> otherTrade =
        runtime.Inventory().GetTradeTransaction(0x200);

    BAHAMUT_REQUIRE(endResult.Succeeded(), "trade session-end guard should process");
    BAHAMUT_REQUIRE((endResult.backendSends.size() == 2 && std::holds_alternative<bahamut::ipc::TradeCancel>(endResult.backendSends[0]) && std::holds_alternative<bahamut::ipc::SessionEndConfirm>(endResult.backendSends[1])), "trade cancel should precede the backend session confirm");
    BAHAMUT_REQUIRE(!endResult.clientSends.empty(), "trade session-end guard should clear its offering cache");
    BAHAMUT_REQUIRE(!runtime.Sessions().Contains(0x100), "trade session-end guard should remove ended session");
    BAHAMUT_REQUIRE(!runtime.Inventory().IsTrading(0x200), "trade session-end guard should clear the other transaction");
    BAHAMUT_REQUIRE(!otherTrade.has_value(), "trade session-end guard should release the original relation");
    BAHAMUT_REQUIRE(!runtime.DrainPendingSessionSends(0x200).empty(), "trade session-end guard should clear the other offering cache");
}

TEST_CASE("Map runtime rejects invalid trade starts", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacter()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    bahamut::map::EventRuntimeResult missingSession =
        runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x300, 0x200);
    bahamut::map::EventRuntimeResult missingOther =
        runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x300);
    bahamut::map::EventRuntimeResult selfTrade =
        runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x100);
    bahamut::map::EventRuntimeResult staleRelation =
        runtime.Inventory().StartTradeTransaction(0, 0x100, 0x200);
    bahamut::map::EventRuntimeResult ok =
        runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    bahamut::map::EventRuntimeResult duplicate =
        runtime.Inventory().StartTradeTransaction(0x8000000000000043ULL, 0x100, 0x200);

    BAHAMUT_REQUIRE((!missingSession.Succeeded() && missingSession.error == bahamut::map::EventRuntimeError::MissingSession), "trade start should reject missing host session");
    BAHAMUT_REQUIRE((!missingOther.Succeeded() && missingOther.error == bahamut::map::EventRuntimeError::MissingTradePartner), "trade start should reject missing other trader");
    BAHAMUT_REQUIRE((!selfTrade.Succeeded() && selfTrade.error == bahamut::map::EventRuntimeError::SelfTrade), "trade start should reject self trade");
    BAHAMUT_REQUIRE((!staleRelation.Succeeded() && staleRelation.error == bahamut::map::EventRuntimeError::StaleTradeRelation), "trade start should reject stale relation");
    BAHAMUT_REQUIRE(ok.Succeeded(), "trade start setup should succeed before duplicate check");
    BAHAMUT_REQUIRE((!duplicate.Succeeded() && duplicate.error == bahamut::map::EventRuntimeError::DuplicateTradeTransaction), "trade start should reject duplicate active transaction");
}

TEST_CASE("Map runtime adds trade item from normal package", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    auto* session = runtime.Sessions().GetSession(0x100);
    auto* bag     = FindCharacterItemPackage(*session->character, bahamut::map::kCharacterItemPackageNormal);
    REQUIRE(bag != nullptr);
    bag->items[0].quantity = 9;

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    bahamut::map::EventRuntimeResult result =
        runtime.Inventory().AddTradeItem(0x100, 2, bahamut::map::kCharacterItemPackageNormal, 0, 2);
    std::optional<bahamut::map::MapTradeTransactionState> trade =
        runtime.Inventory().GetTradeTransaction(0x100);
    const bahamut::map::MapRuntimeResult peerCache = runtime.ProcessDrainPendingSends(0x200);

    BAHAMUT_REQUIRE(result.Succeeded(), "trade add item should succeed");
    BAHAMUT_REQUIRE((trade.has_value() && trade->offeringPackage.slots[2].has_value()), "trade add item should store offering slot");
    BAHAMUT_REQUIRE(trade->offeringPackage.slots[2]->sourcePackageId == bahamut::map::kCharacterItemPackageNormal, "trade offering slot should preserve source package");
    BAHAMUT_REQUIRE(trade->offeringPackage.slots[2]->sourceSlot == 0, "trade offering slot should preserve source slot");
    BAHAMUT_REQUIRE(trade->offeringPackage.slots[2]->tradeQuantity == 2, "trade offering slot should preserve trade quantity");
    BAHAMUT_REQUIRE(trade->offeringPackage.slots[2]->item.serverItemId == 5001, "trade offering slot should snapshot source item");
    BAHAMUT_REQUIRE((session != nullptr && session->character.has_value() && !session->character->itemPackages[0].items[0].dealing.has_value()), "trade add item should not mutate saved source item dealing state");
    CHECK(bag->items[0].quantity == 9);
    CHECK(bag->items[1].serverItemId == 5002);
    REQUIRE(result.clientSends.size() == 10);
    CheckTradeSourceRows(result.clientSends, 0x100, { { 0, 5001, 9, 2 } });
    const auto ownerCache = std::span(result.clientSends).subspan(5);
    CHECK(ownerCache[0].payload.at(0) == 2);
    BAHAMUT_REQUIRE(peerCache.clientSends.size() == 5, "trade add item should queue the peer cache");
    BAHAMUT_REQUIRE(HasOpcode(ownerCache[0], bahamut::protocol::MapServerOpcode::InventoryBeginChange), "trade add item should begin self inventory update");
    BAHAMUT_REQUIRE(HasOpcode(ownerCache[1], bahamut::protocol::MapServerOpcode::InventorySetBegin), "trade add item should begin self trade package");
    BAHAMUT_REQUIRE(ReadUInt16At(ownerCache[1].payload, 4) == bahamut::map::kTradeOfferingPackageCapacity, "trade add item should use trade package capacity");
    BAHAMUT_REQUIRE(ReadUInt16At(ownerCache[1].payload, 6) == bahamut::map::kTradeOfferingPackageId, "trade add item should use trade package id");
    BAHAMUT_REQUIRE(HasOpcode(ownerCache[2], bahamut::protocol::MapServerOpcode::LinkedItemListX01), "trade add item should project linked item to owner");
    BAHAMUT_REQUIRE(ReadUInt16At(ownerCache[2].payload, 0) == 2, "trade linked item should use trade slot");
    BAHAMUT_REQUIRE(ReadUInt16At(ownerCache[2].payload, 2) == 0, "trade linked item should use source slot");
    BAHAMUT_REQUIRE(ReadUInt16At(ownerCache[2].payload, 4) == bahamut::map::kCharacterItemPackageNormal, "trade linked item should use source package");
    BAHAMUT_REQUIRE(HasOpcode(ownerCache[3], bahamut::protocol::MapServerOpcode::InventorySetEnd), "trade add item should end self trade package");
    BAHAMUT_REQUIRE(HasOpcode(ownerCache[4], bahamut::protocol::MapServerOpcode::InventoryEndChange), "trade add item should end self inventory update");
    BAHAMUT_REQUIRE(HasOpcode(peerCache.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX01), "trade add item should project item package to other trader");
    BAHAMUT_REQUIRE(peerCache.clientSends[2].header.sourceId == 0x100, "peer trade cache should retain the offering owner's source actor");
    BAHAMUT_REQUIRE(ReadUInt64At(peerCache.clientSends[2].payload, 0x00) == 5001, "trade item cache should preserve server item id");
    BAHAMUT_REQUIRE(ReadUInt32At(peerCache.clientSends[2].payload, 0x08) == 9, "trade item cache should preserve source stack quantity");
    BAHAMUT_REQUIRE(ReadUInt32At(peerCache.clientSends[2].payload, 0x0C) == 6001, "trade item cache should preserve item id");
    BAHAMUT_REQUIRE(ReadUInt16At(peerCache.clientSends[2].payload, 0x10) == 2, "trade item cache should use trade slot");
    BAHAMUT_REQUIRE(ReadUInt32At(peerCache.clientSends[2].payload, 0x1C) == 2, "trade item cache should expose trade quantity");

    const auto refresh = bahamut::map::BuildFullItemPackagePlan(0x100, *bag);
    REQUIRE(refresh.Succeeded());
    REQUIRE(refresh.entries.size() == 3);
    REQUIRE(refresh.entries[1].packet.has_value());
    const auto& rows = *refresh.entries[1].packet;
    REQUIRE(HasOpcode(rows, bahamut::protocol::MapServerOpcode::InventoryListX08));
    CHECK(ReadUInt32At(rows.payload, 0x08) == 9);
    CHECK(ReadUInt32At(rows.payload, 0x1C) == 2);
    const auto sibling = bahamut::protocol::map::kInventoryItemRecordSize;
    CHECK(ReadUInt64At(rows.payload, sibling) == 5002);
    CHECK(ReadUInt32At(rows.payload, sibling + 0x1C) == 0);
}

TEST_CASE("Map runtime removes and clears trade items", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    (void)runtime.ProcessDrainPendingSends(0x200);
    (void)runtime.Inventory().AddTradeItem(0x100, 1, bahamut::map::kCharacterItemPackageNormal, 1, 1);
    (void)runtime.ProcessDrainPendingSends(0x200);
    bahamut::map::EventRuntimeResult                      remove     = runtime.Inventory().RemoveTradeItem(0x100, 0);
    const bahamut::map::MapRuntimeResult                  peerRemove = runtime.ProcessDrainPendingSends(0x200);
    std::optional<bahamut::map::MapTradeTransactionState> afterRemove =
        runtime.Inventory().GetTradeTransaction(0x100);
    bahamut::map::EventRuntimeResult                      clear     = runtime.Inventory().ClearTradeItems(0x100);
    const bahamut::map::MapRuntimeResult                  peerClear = runtime.ProcessDrainPendingSends(0x200);
    std::optional<bahamut::map::MapTradeTransactionState> afterClear =
        runtime.Inventory().GetTradeTransaction(0x100);

    BAHAMUT_REQUIRE(remove.Succeeded(), "trade remove item should succeed");
    BAHAMUT_REQUIRE((afterRemove.has_value() && !afterRemove->offeringPackage.slots[0].has_value()), "trade remove item should clear selected slot");
    BAHAMUT_REQUIRE(afterRemove->offeringPackage.slots[1].has_value(), "trade remove item should preserve other offered slots");
    REQUIRE(remove.clientSends.size() == 10);
    CheckTradeSourceRows(remove.clientSends, 0x100, { { 0, 5001, 2, 0 }, { 1, 5002, 1, 1 } });
    BAHAMUT_REQUIRE(peerRemove.clientSends.size() == 5, "trade remove item should queue the peer cache");
    BAHAMUT_REQUIRE(HasOpcode(remove.clientSends[7], bahamut::protocol::MapServerOpcode::LinkedItemListX01), "trade remove item should project remaining linked item");
    BAHAMUT_REQUIRE(ReadUInt16At(remove.clientSends[7].payload, 0) == 1, "trade remove item should project remaining trade slot");
    BAHAMUT_REQUIRE(HasOpcode(peerRemove.clientSends[2], bahamut::protocol::MapServerOpcode::InventoryListX01), "trade remove item should project remaining item to other trader");
    BAHAMUT_REQUIRE(peerRemove.clientSends[2].header.sourceId == 0x100, "peer remove cache should retain the offering owner's source actor");
    BAHAMUT_REQUIRE(ReadUInt16At(peerRemove.clientSends[2].payload, 0x10) == 1, "trade remove item should project remaining item trade slot");
    BAHAMUT_REQUIRE(clear.Succeeded(), "trade clear items should succeed");
    BAHAMUT_REQUIRE(afterClear.has_value(), "trade clear items should preserve active transaction");
    BAHAMUT_REQUIRE((!afterClear->offeringPackage.slots[0].has_value() && !afterClear->offeringPackage.slots[1].has_value() && !afterClear->offeringPackage.slots[2].has_value() && !afterClear->offeringPackage.slots[3].has_value()), "trade clear items should clear every offering slot");
    REQUIRE(clear.clientSends.size() == 9);
    CheckTradeSourceRows(clear.clientSends, 0x100, { { 1, 5002, 1, 0 } });
    BAHAMUT_REQUIRE(peerClear.clientSends.size() == 4, "trade clear items should queue the peer empty cache");
    BAHAMUT_REQUIRE(!ContainsOpcode(clear, bahamut::protocol::MapServerOpcode::LinkedItemListX01), "trade clear items should not send linked rows");
    CHECK(CountOpcode(clear.clientSends, bahamut::protocol::MapServerOpcode::InventoryListX01) == 1);
}

TEST_CASE("Map runtime restores current source rows when closing trade", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");
    REQUIRE(runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200).Succeeded());

    constexpr auto normal = bahamut::map::kCharacterItemPackageNormal;
    REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, normal, 0, 1).Succeeded());
    auto* session = runtime.Sessions().GetSession(0x100);
    auto* bag     = FindCharacterItemPackage(*session->character, normal);
    REQUIRE(bag != nullptr);

    SECTION("replacing an offer restores the old row and cancel restores the new row")
    {
        bag->items[0].quantity = 3;
        const auto replace     = runtime.Inventory().AddTradeItem(0x100, 0, normal, 1, 1);
        REQUIRE(replace.Succeeded());
        CheckTradeSourceRows(replace.clientSends, 0x100, { { 0, 5001, 3, 0 }, { 1, 5002, 1, 1 } });

        const auto cancel = runtime.Inventory().CancelTradeTransaction(0x100);
        REQUIRE(cancel.Succeeded());
        REQUIRE(cancel.clientSends.size() == 10);
        CheckTradeSourceRows(cancel.clientSends, 0x100, { { 1, 5002, 1, 0 } });
        CHECK(bag->tradeQuantities.empty());
    }

    SECTION("fresh resync preserves the live offer and cannot resurrect a closed offer")
    {
        auto saved = *session->character;
        FindCharacterItemPackage(saved, normal)->tradeQuantities.clear();
        const auto publishedCount = [&](const bahamut::map::CharacterCore& snapshot)
        {
            std::vector<bahamut::protocol::SubPacket> sends;
            REQUIRE(bahamut::map::BuildInventoryResync(0x100, snapshot, *session->character, sends));
            const auto row = FindOpcodeIndex(sends, bahamut::protocol::MapServerOpcode::InventoryListX08);
            REQUIRE(row.has_value());
            REQUIRE(ReadUInt64At(sends[*row].payload, 0) == 5001);
            return ReadUInt32At(sends[*row].payload, 0x1C);
        };

        CHECK(publishedCount(saved) == 1);
        bahamut::map::ApplyAirshipInventory(*session->character, saved, 0);
        const auto* applied = FindCharacterItemPackage(*session->character, normal);
        REQUIRE(applied != nullptr);
        CHECK(bahamut::map::BuildInventoryItemPacketData(*applied, 0).dealingAttached3 == 1);

        const auto stale = *session->character;
        REQUIRE(runtime.Inventory().CancelTradeTransaction(0x100).Succeeded());
        CHECK(publishedCount(stale) == 0);
        bahamut::map::ApplyAirshipInventory(*session->character, stale, 0);
        applied = FindCharacterItemPackage(*session->character, normal);
        REQUIRE(applied != nullptr);
        CHECK(applied->tradeQuantities.empty());
    }

    SECTION("an ordinary Airship read preserves the offer")
    {
        REQUIRE(runtime.Movement().EnsureAirshipRecovered(0x100).Succeeded());
        REQUIRE(runtime.Inventory().IsTrading(0x100));
        const auto* applied = FindCharacterItemPackage(*session->character, normal);
        REQUIRE(applied != nullptr);
        CHECK(bahamut::map::BuildInventoryItemPacketData(*applied, 0).dealingAttached3 == 1);
    }

    SECTION("a fenced Airship resync closes the offer and sends a cleared row")
    {
        session->airshipInventoryStatus = bahamut::map::AirshipInventoryStatus::CacheResyncRequired;
        const auto recovered            = runtime.Movement().EnsureAirshipRecovered(0x100);
        REQUIRE(recovered.Succeeded());
        CHECK_FALSE(runtime.Inventory().IsTrading(0x100));
        const auto row = FindOpcodeIndex(recovered.clientSends, bahamut::protocol::MapServerOpcode::InventoryListX08);
        REQUIRE(row.has_value());
        CHECK(ReadUInt64At(recovered.clientSends[*row].payload, 0) == 5001);
        CHECK(ReadUInt32At(recovered.clientSends[*row].payload, 0x1C) == 0);
        const auto* applied = FindCharacterItemPackage(*session->character, normal);
        REQUIRE(applied != nullptr);
        CHECK(applied->tradeQuantities.empty());
    }

    SECTION("a reused bag slot is left alone")
    {
        bag->items[0].serverItemId = 6201;
        CHECK(bahamut::map::BuildInventoryItemPacketData(*bag, 0).dealingAttached3 == 0);
        const auto cancel = runtime.Inventory().CancelTradeTransaction(0x100);
        REQUIRE(cancel.Succeeded());
        REQUIRE(cancel.clientSends.size() == 5);
        CHECK(ReadUInt16At(cancel.clientSends[1].payload, 6) == bahamut::map::kTradeOfferingPackageId);
        CHECK(bag->items[0].serverItemId == 6201);
        CHECK(bag->tradeQuantities.empty());
    }

    SECTION("a moved item does not carry its old slot's projection")
    {
        std::swap(bag->items[0], bag->items[1]);
        CHECK(bahamut::map::BuildInventoryItemPacketData(*bag, 0).dealingAttached3 == 0);
        CHECK(bahamut::map::BuildInventoryItemPacketData(*bag, 1).dealingAttached3 == 0);
        REQUIRE(runtime.Inventory().CancelTradeTransaction(0x100).Succeeded());
        CHECK(bag->tradeQuantities.empty());
    }
}

TEST_CASE("Map runtime trade item operation clears accepted flags", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    (void)runtime.Inventory().AcceptTrade(0x100, true);
    (void)runtime.Inventory().AcceptTrade(0x200, true);
    bahamut::map::EventRuntimeResult add =
        runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);

    BAHAMUT_REQUIRE(add.Succeeded(), "trade add item after accept should succeed");
    BAHAMUT_REQUIRE((!runtime.Inventory().IsTradeAccepted(0x100) && !runtime.Inventory().IsTradeAccepted(0x200)), "trade item operation should invalidate both accepted flags");
}

TEST_CASE("Map runtime routes Lua trade command actions", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry zoneRegistry = MakeZoneRegistry();
    FakeMapLuaRuntime          luaRuntime;

    bahamut::map::MapLuaRuntimeAction addItem;
    addItem.kind                = bahamut::map::MapLuaRuntimeActionKind::TradeAddItem;
    addItem.actorId             = 0x100;
    addItem.tradeSlot           = 1;
    addItem.sourceItemPackageId = bahamut::map::kCharacterItemPackageNormal;
    addItem.sourceItemSlot      = 0;
    addItem.quantity            = 1;

    bahamut::map::MapLuaRuntimeAction acceptTrade;
    acceptTrade.kind          = bahamut::map::MapLuaRuntimeActionKind::TradeAccept;
    acceptTrade.tradeAccepted = true;

    luaRuntime.eventRuntimeActions = { addItem, acceptTrade };

    bahamut::map::SeededMapRuntime runtime(zoneRegistry, luaRuntime);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x410, 0x510, 0, "commandContent", { 0x0F });
    BAHAMUT_REQUIRE(eventStart.has_value(), "runtime Lua trade command action packet should build");

    bahamut::map::MapRuntimeResult startResult =
        ProcessClientPacket(runtime, *eventStart);
    std::optional<bahamut::map::MapTradeTransactionState> hostTrade =
        runtime.Inventory().GetTradeTransaction(0x100);
    std::optional<bahamut::map::MapTradeTransactionState> otherTrade =
        runtime.Inventory().GetTradeTransaction(0x200);

    BAHAMUT_REQUIRE(startResult.Succeeded(), "runtime Lua trade command actions should process");
    REQUIRE(startResult.clientSends.size() == 10);
    CheckTradeSourceRows(startResult.clientSends, 0x100, { { 0, 5001, 2, 1 } });
    REQUIRE(HasOpcode(startResult.clientSends[7], bahamut::protocol::MapServerOpcode::LinkedItemListX01));
    CHECK(ReadUInt16At(startResult.clientSends[7].payload, 0) == 1);
    BAHAMUT_REQUIRE(runtime.ProcessDrainPendingSends(0x200).clientSends.size() == 5, "runtime Lua trade add should queue the peer cache");
    BAHAMUT_REQUIRE((hostTrade.has_value() && hostTrade->offeringPackage.slots[1].has_value()), "runtime Lua trade add should store offering slot");
    BAHAMUT_REQUIRE((hostTrade.has_value() && hostTrade->offeringPackage.slots[1]->sourceSlot == 0), "runtime Lua trade add should preserve source slot");
    BAHAMUT_REQUIRE(runtime.Inventory().IsTradeAccepted(0x100), "runtime Lua trade accept should mark selected player accepted");
    BAHAMUT_REQUIRE((otherTrade.has_value() && otherTrade->otherTraderAccepted), "runtime Lua trade accept should mirror selected acceptance to other trader");
}

TEST_CASE("Map runtime rejects invalid trade item operations", "[map][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> characterFixtures;
    characterFixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    bahamut::map::ZoneRegistry     zoneRegistry = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zoneRegistry);

    StartHydratedSession(characterFixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(characterFixtures, runtime, 0x200, "Bahamut Guest");

    bahamut::map::EventRuntimeResult noTrade =
        runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    (void)runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, 0x200);
    bahamut::map::EventRuntimeResult invalidSlot =
        runtime.Inventory().AddTradeItem(0x100, 4, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    bahamut::map::EventRuntimeResult missingPackage =
        runtime.Inventory().AddTradeItem(0x100, 0, 0xEEEE, 0, 1);
    bahamut::map::EventRuntimeResult missingItem =
        runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 9, 1);
    bahamut::map::EventRuntimeResult zeroQuantity =
        runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 0);
    bahamut::map::EventRuntimeResult overQuantity =
        runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 3);
    bahamut::map::EventRuntimeResult firstOffer =
        runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    bahamut::map::EventRuntimeResult duplicateOffer =
        runtime.Inventory().AddTradeItem(0x100, 1, bahamut::map::kCharacterItemPackageNormal, 0, 1);
    bahamut::map::EventRuntimeResult invalidRemove =
        runtime.Inventory().RemoveTradeItem(0x100, 4);

    BAHAMUT_REQUIRE((noTrade.Succeeded() && noTrade.clientSends.empty()), "trade add item should no-op when no trade is active");
    BAHAMUT_REQUIRE((!invalidSlot.Succeeded() && invalidSlot.error == bahamut::map::EventRuntimeError::InvalidTradeSlot), "trade add item should reject invalid trade slot");
    BAHAMUT_REQUIRE((!missingPackage.Succeeded() && missingPackage.error == bahamut::map::EventRuntimeError::InvalidArgument), "trade add item should reject non-normal source package");
    BAHAMUT_REQUIRE((!missingItem.Succeeded() && missingItem.error == bahamut::map::EventRuntimeError::MissingTradeItem), "trade add item should reject missing source item");
    BAHAMUT_REQUIRE((!zeroQuantity.Succeeded() && zeroQuantity.error == bahamut::map::EventRuntimeError::InvalidArgument), "trade add item should reject zero quantity");
    BAHAMUT_REQUIRE((!overQuantity.Succeeded() && overQuantity.error == bahamut::map::EventRuntimeError::InvalidArgument), "trade add item should reject quantity beyond the source stack");
    BAHAMUT_REQUIRE(firstOffer.Succeeded(), "trade add item should accept the first source offer");
    BAHAMUT_REQUIRE((!duplicateOffer.Succeeded() && duplicateOffer.error == bahamut::map::EventRuntimeError::InvalidArgument), "trade add item should reject duplicate source offers");
    BAHAMUT_REQUIRE((!invalidRemove.Succeeded() && invalidRemove.error == bahamut::map::EventRuntimeError::InvalidTradeSlot), "trade remove item should reject invalid trade slot");
}

namespace
{

struct TradeRangeFixture
{
    static constexpr std::uint64_t       relation = 0x8000000000000042ULL;
    static constexpr std::uint32_t       command  = bahamut::map::kStaticActorIdBase | 24218U;
    std::vector<bahamut::test::TestChar> fixtures;
    bahamut::map::ZoneRegistry           zones = MakeZoneRegistry({ 23001, 23002 });
    bahamut::map::SeededMapRuntime       runtime{ zones };

    explicit TradeRangeFixture(bool offerGil = false)
    {
        Initialize(offerGil);
    }

    explicit TradeRangeFixture(FakeMapLuaRuntime& luaRuntime)
    : runtime(zones, luaRuntime)
    {
        Initialize();
    }

    void Initialize(bool offerGil = false)
    {
        auto character          = MakeCharacterWithTwoNormalItems();
        character.parameters.hp = 100U;
        if (offerGil)
        {
            auto* currency = FindCharacterItemPackage(character, bahamut::map::kCharacterItemPackageCurrencyCrystals);
            REQUIRE(currency != nullptr);
            currency->items.push_back({ 7001, 1000001, 100, 1 });
        }
        fixtures.push_back(bahamut::test::TestChar::Create(std::move(character)));
        for (const auto id : { 0x100U, 0x200U })
        {
            StartHydratedSession(fixtures, runtime, id, "Range Trader");
            const auto login = BuildLanguageCodePacket(id, 1);
            REQUIRE(login.has_value());
            REQUIRE(ProcessClientPacket(runtime, *login).Succeeded());
            const auto ack = BuildZoneInCompletePacket(id, 1, 0);
            REQUIRE(ack.has_value());
            REQUIRE(ProcessClientPacket(runtime, *ack).Succeeded());
        }
        REQUIRE(runtime.Inventory().StartTradeTransaction(relation, 0x100, 0x200).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1).Succeeded());
        if (offerGil)
        {
            REQUIRE(runtime.Inventory().AddTradeItem(0x100, 1, bahamut::map::kCharacterItemPackageCurrencyCrystals, 0, 40).Succeeded());
            REQUIRE(runtime.Inventory().AddTradeItem(0x200, 1, bahamut::map::kCharacterItemPackageCurrencyCrystals, 0, 10).Succeeded());
        }
        REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
        for (const auto id : { 0x100U, 0x200U })
        {
            auto* session              = runtime.Sessions().GetSession(id);
            session->currentEventOwner = command;
            session->currentEventName  = "commandContent";
            session->currentEventType  = 0;
            static_cast<void>(runtime.DrainPendingSessionSends(id));
        }
    }

    bahamut::map::MapRuntimeResult Move(std::uint32_t id, float x, float y, float z)
    {
        const auto packet = BuildPositionUpdatePacket(id, x, y, z, 0.0F, 2);
        REQUIRE(packet.has_value());
        return ProcessClientPacket(runtime, *packet);
    }

    std::vector<std::vector<std::uint8_t>> Inventory(std::uint32_t id)
    {
        std::vector<std::vector<std::uint8_t>> snapshot;
        for (const auto& package : runtime.Sessions().GetSession(id)->character->itemPackages)
        {
            const auto plan = bahamut::map::BuildFullItemPackagePlan(id, package, {});
            REQUIRE(plan.Succeeded());
            for (const auto& entry : plan.entries)
            {
                snapshot.push_back(entry.packet->payload);
            }
        }
        return snapshot;
    }

    void CheckCanceled(const bahamut::map::MapRuntimeResult& result, std::uint32_t mover, std::uint32_t heldEvent = 0)
    {
        CHECK(result.error == bahamut::map::MapRuntimeError::None);
        REQUIRE(result.terminalTradeCancels.size() == 1);
        CHECK(result.terminalTradeCancels[0].sessionId == mover);
        CHECK(result.terminalTradeCancels[0].relationGroupId == relation);
        CHECK(std::count_if(result.backendSends.begin(), result.backendSends.end(), [](const auto& message)
                            {
                                return std::holds_alternative<bahamut::ipc::TradeCancel>(message);
                            }) == 1);
        CheckClosed(result.clientSends, mover, heldEvent);
    }

    void CheckDeathCanceled(const std::vector<bahamut::protocol::SubPacket>& ownSends, std::uint32_t knockedOut)
    {
        const auto pending = runtime.ProcessDrainPendingSends(knockedOut);
        CHECK(pending.error == bahamut::map::MapRuntimeError::None);
        REQUIRE(pending.backendSends.size() == 1);
        const auto* cancel = std::get_if<bahamut::ipc::TradeCancel>(&pending.backendSends.front());
        REQUIRE(cancel != nullptr);
        CHECK(cancel->sessionId == knockedOut);
        CHECK(cancel->relationGroupId == relation);
        CheckClosed(ownSends, knockedOut);
        CHECK(runtime.ProcessDrainPendingSends(0x100).backendSends.empty());
        CHECK(runtime.ProcessDrainPendingSends(0x200).backendSends.empty());
    }

    void CheckClosed(const std::vector<bahamut::protocol::SubPacket>& ownSends, std::uint32_t mover, std::uint32_t heldEvent = 0)
    {
        for (const auto id : { 0x100U, 0x200U })
        {
            CHECK_FALSE(runtime.Inventory().IsTrading(id));
            CHECK_FALSE(runtime.Inventory().GetTradePartner(id));
            for (const auto& package : runtime.Sessions().GetSession(id)->character->itemPackages)
            {
                CHECK(package.tradeQuantities.empty());
            }
            CHECK(runtime.Sessions().GetSession(id)->currentEventOwner == (id == heldEvent ? command : 0));
            const auto                sends = id == mover ? ownSends : runtime.DrainPendingSessionSends(id);
            std::vector<std::uint8_t> params;
            bahamut::protocol::game::support::AppendLuaActor(params, command);
            bahamut::protocol::game::support::AppendLuaString(params, "processTradeCommandCloseTray");
            bahamut::protocol::game::support::AppendLuaEnd(params);
            const auto close = bahamut::protocol::map::BuildRunEventFunctionPacket(
                id, command, "commandContent", 0, "delegateCommand", params);
            REQUIRE(close.has_value());
            CHECK(std::count_if(sends.begin(), sends.end(), [&](const auto& packet)
                                {
                                    return packet.payload == close->payload;
                                }) == 1);
            CHECK(std::any_of(sends.begin(), sends.end(), [](const auto& packet)
                              {
                                  return HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventorySetBegin) &&
                                         ReadUInt16At(packet.payload, 6) == bahamut::map::kTradeOfferingPackageId;
                              }));
            CheckOnlyTradeEndText(sends, 25040);
            CHECK(runtime.Inventory().CloseTradeTransaction(id).clientSends.empty());
        }
    }
};

} // namespace

TEST_CASE("KO of either trader cancels the open trade without moving items or gil", "[map][trade][ko][map-runtime-trade]")
{
    std::uint32_t knockedOut = 0x100;
    SECTION("initiator KO")
    {
        knockedOut = 0x100;
    }
    SECTION("partner KO")
    {
        knockedOut = 0x200;
    }
    TradeRangeFixture fixture(true);
    const auto        ownBefore  = fixture.Inventory(0x100);
    const auto        peerBefore = fixture.Inventory(0x200);
    auto*             player     = fixture.runtime.Sessions().GetSession(knockedOut);
    REQUIRE(player->character->parameters.hp > 0U);
    bahamut::db::testing::ScopedKeyedFakeDatabase noSettlement;
    const auto                                    damage = fixture.runtime.DamagePlayer(knockedOut, 0U, player->character->parameters.hp, 1000U);
    REQUIRE(damage.Succeeded());
    CHECK(player->character->parameters.hp == 0U);
    CHECK(player->playerState == bahamut::map::PlayerLifeState::KO);
    fixture.CheckDeathCanceled(damage.clientSends, knockedOut);
    CHECK(fixture.Inventory(0x100) == ownBefore);
    CHECK(fixture.Inventory(0x200) == peerBefore);
    CHECK(CurrencyQuantity(fixture.runtime.Sessions().GetSession(0x100)) == 100U);
    CHECK(CurrencyQuantity(fixture.runtime.Sessions().GetSession(0x200)) == 100U);
    CHECK(noSettlement.db.calls.empty());
}

TEST_CASE("Dead state of either trader cancels the open trade", "[map][trade][ko][map-runtime-trade]")
{
    for (const auto deadState : { bahamut::protocol::map::kSetActorStateDead, bahamut::protocol::map::kSetActorStateDead2 })
    {
        for (const auto knockedOut : { 0x100U, 0x200U })
        {
            INFO(deadState);
            INFO(knockedOut);
            TradeRangeFixture                             fixture(true);
            const auto                                    ownBefore  = fixture.Inventory(0x100);
            const auto                                    peerBefore = fixture.Inventory(0x200);
            bahamut::db::testing::ScopedKeyedFakeDatabase noSettlement;
            const auto                                    changed = fixture.runtime.ChangePlayerState(knockedOut, deadState);
            REQUIRE(changed.Succeeded());
            fixture.CheckDeathCanceled(changed.clientSends, knockedOut);
            CHECK(fixture.Inventory(0x100) == ownBefore);
            CHECK(fixture.Inventory(0x200) == peerBefore);
            CHECK(noSettlement.db.calls.empty());
        }
    }
}

TEST_CASE("KO after saved trade preserves exchanged items and gil", "[map][trade][ko][map-runtime-trade]")
{
    for (const auto knockedOut : { 0x100U, 0x200U })
    {
        INFO(knockedOut);
        TradeRangeFixture fixture(true);
        const auto        ownBefore  = fixture.Inventory(0x100);
        const auto        peerBefore = fixture.Inventory(0x200);
        REQUIRE(fixture.runtime.Inventory().CloseTradeTransaction(0x100).Succeeded());
        REQUIRE_FALSE(fixture.runtime.Inventory().IsTrading(0x100));
        REQUIRE_FALSE(fixture.runtime.Inventory().IsTrading(0x200));
        const auto ownAfter  = fixture.Inventory(0x100);
        const auto peerAfter = fixture.Inventory(0x200);
        REQUIRE(ownAfter != ownBefore);
        REQUIRE(peerAfter != peerBefore);
        CHECK(CurrencyQuantity(fixture.runtime.Sessions().GetSession(0x100)) == 70U);
        CHECK(CurrencyQuantity(fixture.runtime.Sessions().GetSession(0x200)) == 130U);
        static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x100));
        static_cast<void>(fixture.runtime.ProcessDrainPendingSends(0x200));
        auto* player = fixture.runtime.Sessions().GetSession(knockedOut);
        REQUIRE(player->character->parameters.hp > 0U);
        bahamut::db::testing::ScopedKeyedFakeDatabase noSettlement;
        const auto                                    damage = fixture.runtime.DamagePlayer(knockedOut, 0U, player->character->parameters.hp, 1000U);
        REQUIRE(damage.Succeeded());
        CHECK(player->playerState == bahamut::map::PlayerLifeState::KO);
        CHECK(fixture.runtime.ProcessDrainPendingSends(0x100).backendSends.empty());
        CHECK(fixture.runtime.ProcessDrainPendingSends(0x200).backendSends.empty());
        CHECK_FALSE(std::any_of(damage.clientSends.begin(), damage.clientSends.end(), [](const auto& packet)
                                {
                                    return HasOpcode(packet, bahamut::protocol::MapServerOpcode::InventorySetBegin) &&
                                           ReadUInt16At(packet.payload, 6) == bahamut::map::kTradeOfferingPackageId;
                                }));
        CHECK(fixture.Inventory(0x100) == ownAfter);
        CHECK(fixture.Inventory(0x200) == peerAfter);
        CHECK(noSettlement.db.calls.empty());
    }
}

TEST_CASE("Accepted movement beyond five XZ yalms cancels both traders", "[map][trade][map-runtime-trade]")
{
    for (const auto mover : { 0x100U, 0x200U })
    {
        INFO(mover);
        TradeRangeFixture                             fixture;
        const auto                                    ownBefore  = fixture.Inventory(0x100);
        const auto                                    peerBefore = fixture.Inventory(0x200);
        bahamut::db::testing::ScopedKeyedFakeDatabase noSettlement;
        const auto                                    result = fixture.Move(mover, 3.0F, 0.0F, 4.01F);
        REQUIRE(result.Succeeded());
        fixture.CheckCanceled(result, mover);
        CHECK(fixture.Inventory(0x100) == ownBefore);
        CHECK(fixture.Inventory(0x200) == peerBefore);
        CHECK(noSettlement.db.calls.empty());
    }
}

TEST_CASE("Accepted movement exactly five XZ yalms keeps trade open", "[map][trade][map-runtime-trade]")
{
    TradeRangeFixture fixture;
    const auto        result = fixture.Move(0x100, 3.0F, 100.0F, 4.0F);
    REQUIRE(result.Succeeded());
    const auto& position = fixture.runtime.Sessions().GetSession(0x100)->character->position;
    CHECK(position.x == 3.0);
    CHECK(position.y == 100.0);
    CHECK(position.z == 4.0);
    CHECK(fixture.runtime.Inventory().IsTrading(0x100));
    CHECK(fixture.runtime.Inventory().IsTrading(0x200));
    CHECK(result.terminalTradeCancels.empty());
    CHECK(result.backendSends.empty());
}

TEST_CASE("Zone change by either trader cancels the open trade", "[map][trade][map-runtime-trade]")
{
    for (const auto mover : { 0x100U, 0x200U })
    {
        INFO(mover);
        TradeRangeFixture              fixture;
        bahamut::map::MapRuntimeResult result;
        REQUIRE(fixture.runtime.Movement().ChangePlayerZone(result, mover, 23002, {}, 3, std::nullopt, 0));
        fixture.CheckCanceled(result, mover);
    }
}

TEST_CASE("Same-zone WarpToActor separates stationary traders and cancels trade", "[map][trade][map-runtime-trade]")
{
    FakeMapLuaRuntime lua;
    TradeRangeFixture fixture(lua);
    auto&             destination = fixture.runtime.Mobs().GetOrCreate(0x40000001);
    destination.zoneId            = 23001;
    destination.position          = { 6.0, 0.0, 0.0, 0.0 };
    bahamut::map::MapLuaRuntimeAction warp;
    warp.kind                     = bahamut::map::MapLuaRuntimeActionKind::WorldManagerWarpToActor;
    warp.actorId                  = destination.actorId;
    lua.eventUpdateRuntimeActions = { warp };
    const auto ownBefore          = fixture.Inventory(0x100);
    const auto peerBefore         = fixture.Inventory(0x200);
    const auto update             = BuildEventUpdatePacket(0x100, 0x100, 0, 0, 0, 0, { 0x0F });
    REQUIRE(update.has_value());
    bahamut::db::testing::ScopedKeyedFakeDatabase noSettlement;
    const auto                                    result = ProcessClientPacket(fixture.runtime, *update);
    REQUIRE(result.Succeeded());
    CHECK(lua.eventUpdateHookCalls == 1);
    CHECK(fixture.runtime.Sessions().GetSession(0x100)->character->position.x == 6.0);
    CHECK(fixture.runtime.Sessions().GetSession(0x200)->character->position.x == 0.0);
    fixture.CheckCanceled(result, 0x100);
    CHECK(fixture.Inventory(0x100) == ownBefore);
    CHECK(fixture.Inventory(0x200) == peerBefore);
    CHECK(noSettlement.db.calls.empty());
}

TEST_CASE("Content instance difference alone cancels the open trade", "[map][trade][map-runtime-trade]")
{
    TradeRangeFixture fixture;
    auto&             own  = *fixture.runtime.Sessions().GetSession(0x100)->character;
    auto&             peer = *fixture.runtime.Sessions().GetSession(0x200)->character;
    REQUIRE(own.EffectiveZoneId() == peer.EffectiveZoneId());
    REQUIRE(own.currentPrivateArea == peer.currentPrivateArea);
    REQUIRE(own.currentPrivateAreaType == peer.currentPrivateAreaType);
    REQUIRE(own.position.x == peer.position.x);
    REQUIRE(own.position.z == peer.position.z);
    own.currentContentInstanceId = peer.currentContentInstanceId + 1;
    const auto result            = fixture.Move(0x100, 0.0F, 0.0F, 0.0F);
    REQUIRE(result.Succeeded());
    fixture.CheckCanceled(result, 0x100);
}

TEST_CASE("Refused trade event teardown does not abort separating movement", "[map][trade][map-runtime-trade]")
{
    for (const auto heldEvent : { 0x100U, 0x200U })
    {
        INFO(heldEvent);
        TradeRangeFixture fixture;
        fixture.runtime.Sessions().GetSession(heldEvent)->foodUseSaving = true;
        const auto refused                                              = fixture.runtime.EndCurrentEvent(heldEvent);
        REQUIRE_FALSE(refused.Succeeded());
        const auto result = fixture.Move(0x100, 6.0F, 0.0F, 0.0F);
        REQUIRE(result.Succeeded());
        CHECK(fixture.runtime.Sessions().GetSession(0x100)->character->position.x == 6.0);
        REQUIRE(fixture.runtime.Players().GetPlayer(0x100) != nullptr);
        CHECK(fixture.runtime.Players().GetPlayer(0x100)->position.x == 6.0);
        fixture.CheckCanceled(result, 0x100, heldEvent);
    }
}

TEST_CASE("Refused trade event teardown does not abort a seamless crossing", "[map][trade][map-runtime-trade]")
{
    TradeRangeFixture              fixture;
    bahamut::map::SeamlessBoundary boundary;
    boundary.id           = 13;
    boundary.regionId     = 101;
    boundary.zoneId1      = 23001;
    boundary.zoneId2      = 23002;
    boundary.zone1Box     = { -2.0, -2.0, 0.0, 2.0 };
    boundary.zone2Box     = { 1.0, -2.0, 4.0, 2.0 };
    boundary.mergeBox     = { 0.0, -2.0, 1.0, 2.0 };
    const auto boundaries = MakeSeamlessBoundaryRegistry({ boundary });
    fixture.runtime.Movement().SetSeamlessBoundaryRegistry(boundaries);
    fixture.runtime.Sessions().GetSession(0x100)->foodUseSaving = true;
    const auto result                                           = fixture.Move(0x100, 2.0F, 0.0F, 0.0F);
    REQUIRE(result.Succeeded());
    CHECK(fixture.runtime.Sessions().GetSession(0x100)->character->currentZoneId == 23002);
    REQUIRE(fixture.runtime.Players().GetPlayer(0x100) != nullptr);
    CHECK(fixture.runtime.Players().GetPlayer(0x100)->zoneId == 23002);
    fixture.CheckCanceled(result, 0x100, 0x100);
}

TEST_CASE("Private area entry by either trader cancels the open trade", "[map][trade][map-runtime-trade]")
{
    for (const auto mover : { 0x100U, 0x200U })
    {
        INFO(mover);
        TradeRangeFixture              fixture;
        bahamut::map::MapRuntimeResult result;
        REQUIRE(fixture.runtime.Movement().ChangePlayerZone(result, mover, 23001, {}, 3, std::string("PrivateAreaMasterPast"), 1));
        fixture.CheckCanceled(result, mover);
    }
}

TEST_CASE("Movement after completed trade preserves exchanged inventory", "[map][trade][map-runtime-trade]")
{
    TradeRangeFixture fixture;
    const auto        ownBefore  = fixture.Inventory(0x100);
    const auto        peerBefore = fixture.Inventory(0x200);
    REQUIRE(fixture.runtime.Inventory().CloseTradeTransaction(0x100).Succeeded());
    REQUIRE_FALSE(fixture.runtime.Inventory().IsTrading(0x100));
    REQUIRE_FALSE(fixture.runtime.Inventory().IsTrading(0x200));
    const auto ownAfter  = fixture.Inventory(0x100);
    const auto peerAfter = fixture.Inventory(0x200);
    REQUIRE(ownAfter != ownBefore);
    REQUIRE(peerAfter != peerBefore);
    static_cast<void>(fixture.runtime.DrainPendingSessionSends(0x200));
    bahamut::db::testing::ScopedKeyedFakeDatabase noSettlement;
    const auto                                    result = fixture.Move(0x100, 6.0F, 0.0F, 0.0F);
    REQUIRE(result.Succeeded());
    CHECK(result.terminalTradeCancels.empty());
    CHECK(result.backendSends.empty());
    CHECK(fixture.Inventory(0x100) == ownAfter);
    CHECK(fixture.Inventory(0x200) == peerAfter);
    CHECK(noSettlement.db.calls.empty());
}

TEST_CASE("Accepted trade scope transfer cancels both offers before confirmation", "[map][trade][map-runtime-trade]")
{
    std::vector<bahamut::test::TestChar> fixtures;
    fixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
    auto                           zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime runtime(zones);
    StartHydratedSession(fixtures, runtime, 0x100, "Bahamut Host");
    StartHydratedSession(fixtures, runtime, 0x200, "Bahamut Guest");
    constexpr std::uint64_t relation = 0x8000000000000042ULL;
    REQUIRE(runtime.Inventory().StartTradeTransaction(relation, 0x100, 0x200).Succeeded());
    REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
    REQUIRE(runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
    static_cast<void>(runtime.DrainPendingSessionSends(0x200));
    const auto                        guestBefore = runtime.Sessions().GetSession(0x200)->character->itemPackages;
    static constexpr std::string_view kExpectedNormalStatusDeleteSql =
        "DELETE FROM chara_status_effects WHERE character_id = ?"
        " AND status_id NOT IN (300005,300007,300008,300009,300010,300011,300014,300015)";
    bahamut::db::testing::ScopedKeyedFakeDatabase noSavedTransfer;
    noSavedTransfer.db.onUpdate(std::string(bahamut::map::kSavePlayerPlayTimeSql), 1);
    noSavedTransfer.db.onUpdate(std::string(bahamut::map::kSavePlayerPositionSql), 1);
    noSavedTransfer.db.onUpdate(std::string(bahamut::map::kSaveRestedExperienceSql), 1);
    noSavedTransfer.db.onUpdate(std::string(bahamut::map::kSavePlayerPoolsSql), 1);
    noSavedTransfer.db.onUpdate(std::string(kExpectedNormalStatusDeleteSql), 0);
    const auto ended = runtime.ProcessSessionEnd({ 0x100, MakeDestination(23002) });
    REQUIRE(ended.Succeeded());
    REQUIRE(ended.backendSends.size() == 2);
    const auto* canceled = std::get_if<bahamut::ipc::TradeCancel>(&ended.backendSends[0]);
    REQUIRE(canceled != nullptr);
    CHECK(canceled->sessionId == 0x100);
    CHECK(canceled->relationGroupId == relation);
    REQUIRE(ended.terminalTradeCancels.size() == 1);
    CHECK(ended.terminalTradeCancels[0].sessionId == 0x100);
    CHECK(ended.terminalTradeCancels[0].relationGroupId == relation);
    CHECK(std::holds_alternative<bahamut::ipc::SessionEndConfirm>(ended.backendSends[1]));
    CHECK_FALSE(runtime.Inventory().IsTrading(0x200));
    CHECK_FALSE(runtime.Inventory().GetTradeTransaction(0x200).has_value());
    CHECK_FALSE(runtime.DrainPendingSessionSends(0x200).empty());
    CHECK(runtime.DrainPendingSessionSends(0x200).empty());
    CHECK(runtime.Inventory().CloseTradeTransaction(0x200).clientSends.empty());
    CHECK(std::all_of(noSavedTransfer.db.calls.begin(), noSavedTransfer.db.calls.end(), [](const auto& call)
                      {
                          return call.query == bahamut::map::kSavePlayerPlayTimeSql || call.query == bahamut::map::kSavePlayerPositionSql ||
                                 call.query == bahamut::map::kSaveRestedExperienceSql || call.query == bahamut::map::kSavePlayerPoolsSql ||
                                 call.query == kExpectedNormalStatusDeleteSql ||
                                 call.query == "START TRANSACTION" || call.query == "COMMIT" ||
                                 call.query == "SET @@autocommit = ?" || call.query == "SELECT @@autocommit";
                      }));
    const auto& guestAfter = runtime.Sessions().GetSession(0x200)->character->itemPackages;
    REQUIRE(guestAfter.size() == guestBefore.size());
    for (std::size_t i = 0; i < guestBefore.size(); ++i)
    {
        REQUIRE(guestAfter[i].items.size() == guestBefore[i].items.size());
        for (std::size_t j = 0; j < guestBefore[i].items.size(); ++j)
        {
            CHECK(guestAfter[i].items[j].serverItemId == guestBefore[i].items[j].serverItemId);
            CHECK(guestAfter[i].items[j].quantity == guestBefore[i].items[j].quantity);
        }
    }
}

TEST_CASE("Stale trade teardown preserves the replacement relation", "[map][trade][map-runtime-trade]")
{
    for (const bool replaceSession : { false, true })
    {
        INFO(replaceSession);
        std::vector<bahamut::test::TestChar> fixtures;
        fixtures.push_back(bahamut::test::TestChar::Create(MakeCharacterWithTwoNormalItems()));
        auto                           zones = MakeZoneRegistry();
        bahamut::map::SeededMapRuntime runtime(zones);
        for (const auto id : { 0x100U, 0x200U, 0x300U })
        {
            StartHydratedSession(fixtures, runtime, id, "Packet Trader");
        }
        constexpr std::uint64_t oldRelation = 0x8000000000000042ULL;
        constexpr std::uint64_t replacement = 0x8000000000000055ULL;
        REQUIRE(runtime.Inventory().StartTradeTransaction(oldRelation, 0x100, 0x200).Succeeded());
        const auto original = runtime.Inventory().GetTradeTransaction(0x100);
        REQUIRE(original.has_value());
        REQUIRE(runtime.Inventory().CancelTradeTransaction(0x200).Succeeded());
        REQUIRE(runtime.Inventory().StartTradeTransaction(replacement, 0x300, 0x200).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(0x200, 1, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(0x300, 2, bahamut::map::kCharacterItemPackageNormal, 1, 1).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(0x300, true).Succeeded());
        runtime.Sessions().GetSession(0x100)->activeTradeTransaction = *original;
        const auto peerBefore                                        = runtime.Inventory().GetTradeTransaction(0x200);
        const auto replacementHostBefore                             = runtime.Inventory().GetTradeTransaction(0x300);
        REQUIRE(peerBefore.has_value());
        REQUIRE(replacementHostBefore.has_value());
        static_cast<void>(runtime.DrainPendingSessionSends(0x200));
        static_cast<void>(runtime.DrainPendingSessionSends(0x300));
        const auto result = replaceSession ? runtime.ProcessSessionBegin({ 0x100, true }) : runtime.ProcessSessionEnd({ 0x100, MakeDestination(23002) });
        REQUIRE(result.Succeeded());
        REQUIRE(result.terminalTradeCancels.size() == 1);
        CHECK(result.terminalTradeCancels[0].sessionId == 0x100);
        CHECK(result.terminalTradeCancels[0].relationGroupId == oldRelation);
        CHECK(std::count_if(result.backendSends.begin(), result.backendSends.end(), [](const auto& message)
                            {
                                return std::holds_alternative<bahamut::ipc::TradeCancel>(message);
                            }) == 1);
        const auto checkPreserved = [&](std::uint32_t id, const bahamut::map::MapTradeTransactionState& before)
        {
            const auto after = runtime.Inventory().GetTradeTransaction(id);
            REQUIRE(after.has_value());
            CHECK(after->relationGroupId == before.relationGroupId);
            CHECK(after->hostActorId == before.hostActorId);
            CHECK(after->otherActorId == before.otherActorId);
            CHECK(after->otherTraderActorId == before.otherTraderActorId);
            CHECK(after->isAccepted == before.isAccepted);
            CHECK(after->otherTraderAccepted == before.otherTraderAccepted);
            CHECK(after->otherTraderIsTrading == before.otherTraderIsTrading);
            CHECK(after->offeringPackage.packageId == before.offeringPackage.packageId);
            CHECK(after->offeringPackage.capacity == before.offeringPackage.capacity);
            for (std::size_t i = 0; i < before.offeringPackage.slots.size(); ++i)
            {
                const auto& expected = before.offeringPackage.slots[i];
                const auto& observed = after->offeringPackage.slots[i];
                REQUIRE(observed.has_value() == expected.has_value());
                if (!expected.has_value())
                {
                    continue;
                }
                CHECK(observed->sourcePackageId == expected->sourcePackageId);
                CHECK(observed->sourceSlot == expected->sourceSlot);
                CHECK(observed->tradeQuantity == expected->tradeQuantity);
                CHECK(observed->item.serverItemId == expected->item.serverItemId);
                CHECK(observed->item.itemId == expected->item.itemId);
                CHECK(observed->item.quantity == expected->item.quantity);
                CHECK(observed->item.quality == expected->item.quality);
                CHECK_FALSE(expected->item.modifiers.has_value());
                CHECK_FALSE(observed->item.modifiers.has_value());
                CHECK_FALSE(expected->item.dealing.has_value());
                CHECK_FALSE(observed->item.dealing.has_value());
            }
            CHECK(runtime.DrainPendingSessionSends(id).empty());
        };
        checkPreserved(0x200, *peerBefore);
        checkPreserved(0x300, *replacementHostBefore);
    }
}

TEST_CASE("Bazaar purchase preparation freezes the priced source without issuing a sale", "[map][trade][bazaar][map-runtime-trade]")
{
    using namespace bahamut::map;
    auto buyer         = MakeCharacter();
    buyer.id           = 0x100;
    buyer.itemPackages = {
        { kCharacterItemPackageNormal, {} },
        { kCharacterItemPackageCurrencyCrystals, { { 0x10001, 1000001, 1000, 1, std::nullopt, std::nullopt } } }
    };
    auto seller = MakeCharacter();
    seller.id   = 0x200;
    CharacterInventoryItem listing{ 9007199254741001ULL, 10001006, 5, 2, CharacterItemModifiers{}, CharacterItemDealing{} };
    listing.modifiers.reset();
    listing.dealing->dealingMode      = 2;
    listing.dealing->dealingTag       = 0xc9;
    listing.dealing->bazaarMode       = 12;
    listing.dealing->dealingAttached2 = 20;
    seller.itemPackages               = {
        { kCharacterItemPackageNormal, {} },
        { kCharacterItemPackageBazaar, { listing } },
        { kCharacterItemPackageCurrencyCrystals, { { 0x20001, 1000001, 200, 1, std::nullopt, std::nullopt } } }
    };
    MapLuaItemEntry stock;
    stock.itemId   = listing.itemId;
    stock.category = "Normal/Material";
    stock.maxStack = 99;
    MapLuaItemEntry gil;
    gil.itemId = 1000001;
    MapLuaBazaarPurchaseRequest request{ seller.id, 0x71, kCharacterItemPackageBazaar, 0, 2, 40, listing.itemId };
    const auto                  pending = PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0);
    REQUIRE(pending.pending);
    CHECK(pending.listing.serverItemId == listing.serverItemId);
    CHECK_FALSE(pending.listing.modifiers);
    CHECK(pending.listing.dealing->dealingAttached2 == 20);
    CHECK(pending.request.itemRefUnknown == 0x71);
    CHECK(pending.buyerCopy.itemPackages[1].items.front().quantity == 960);
    CHECK(pending.buyerCopy.itemPackages[0].items.front().quantity == 2);
    CHECK(pending.buyerCopy.itemPackages[0].items.front().quality == 2);
    CHECK(pending.sellerCopy.itemPackages[1].items.front().quantity == 3);
    CHECK(pending.sellerCopy.itemPackages[2].items.front().quantity == 240);
    CHECK(buyer.itemPackages[1].items.front().quantity == 1000);
    CHECK(seller.itemPackages[1].items.front().quantity == 5);
    seller.itemPackages[1].items.front().modifiers             = CharacterItemModifiers{};
    seller.itemPackages[1].items.front().modifiers->durability = 12345;
    seller.itemPackages[1].items.front().modifiers->param1     = 101;
    seller.itemPackages[1].items.front().modifiers->spiritbind = 4321;
    CHECK(PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0).error == "held_modified_partial");
    request.quantity    = 5;
    request.quotedTotal = 100;
    const auto whole    = PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0);
    REQUIRE(whole.pending);
    CHECK(whole.buyerCopy.itemPackages[0].items.front().serverItemId == listing.serverItemId);
    CHECK(whole.buyerCopy.itemPackages[0].items.front().modifiers->durability == 12345);
    CHECK(whole.buyerCopy.itemPackages[0].items.front().modifiers->param1 == 101);
    // The buyer's copy loses the bond and the saved modifier row is rewritten.
    CHECK(whole.buyerCopy.itemPackages[0].items.front().modifiers->spiritbind == 0);
    CHECK(seller.itemPackages[1].items.front().modifiers->spiritbind == 4321);
    CHECK(std::ranges::count_if(whole.buyerChanges, [](const ItemChange& change)
                                {
                                    return change.kind == ItemChangeKind::UpdateItemDurability && change.item.modifiers->spiritbind == 0;
                                }) == 1);
    CHECK_FALSE(whole.buyerCopy.itemPackages[0].items.front().dealing);
    seller.itemPackages[1].items.front().modifiers.reset();
    request.quantity    = 2;
    request.quotedTotal = 41;
    CHECK(PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0).error == "stale_quote");
    request.quotedTotal                                      = 40;
    seller.itemPackages[1].items.front().dealing->bazaarMode = 14;
    CHECK(PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0).error == "held_mode");
    // [CL] Mode 13 prices the whole count: attached2 is the total and a partial
    // take is refused.
    seller.itemPackages[1].items.front().dealing->bazaarMode       = 13;
    seller.itemPackages[1].items.front().dealing->dealingAttached2 = 90;
    CHECK(PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0).error == "invalid_listing");
    request.quantity    = 5;
    request.quotedTotal = 100;
    CHECK(PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0).error == "stale_quote");
    request.quotedTotal = 90;
    const auto lot      = PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0);
    REQUIRE(lot.pending);
    CHECK(lot.buyerCopy.itemPackages[1].items.front().quantity == 910);
    CHECK(lot.sellerCopy.itemPackages[2].items.front().quantity == 290);
    CHECK(lot.buyerCopy.itemPackages[0].items.front().quantity == 5);
    CHECK(lot.sellerCopy.itemPackages[1].items.empty());
    seller.itemPackages[1].items.front().dealing->dealingAttached2 = 20;
    request.quantity                                               = 2;
    request.quotedTotal                                            = 40;
    seller.itemPackages[1].items.front().dealing->bazaarMode       = 11;
    seller.itemPackages[1].items.front().quantity                  = 1;
    request.quantity                                               = 1;
    request.quotedTotal                                            = 20;
    stock.maxStack                                                 = 1;
    const auto single                                              = PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0);
    REQUIRE(single.pending);
    CHECK(single.buyerCopy.itemPackages[0].items.front().serverItemId == listing.serverItemId);
    CHECK_FALSE(single.buyerCopy.itemPackages[0].items.front().dealing);
    CHECK(single.sellerCopy.itemPackages[1].items.empty());
    // The buyer pays the listed total; the seller receives it less the tax, rounded down.
    seller.itemPackages[1].items.front().dealing->dealingAttached2 = 509;
    request.quotedTotal                                            = 509;
    for (const auto& [taxPercent, proceeds] : { std::pair{ 10, 459U }, std::pair{ 5, 484U } })
    {
        const auto taxed = PrepareBazaarPurchase(buyer, seller, request, stock, gil, static_cast<std::uint8_t>(taxPercent));
        REQUIRE(taxed.pending);
        CHECK(taxed.buyerCopy.itemPackages[1].items.front().quantity == 1000 - 509);
        CHECK(taxed.sellerCopy.itemPackages[2].items.front().quantity == 200 + proceeds);
    }
    seller.itemPackages[1].items.front().dealing->dealingAttached2 = 20;
    request.quotedTotal                                            = 20;
    buyer.itemPackages[1].items.front().quantity                   = 19;
    CHECK(PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0).error == "insufficient_gil");
    buyer.itemPackages[1].items.front().quantity  = 1000;
    seller.itemPackages[2].items.front().quantity = std::numeric_limits<std::uint32_t>::max();
    CHECK(PrepareBazaarPurchase(buyer, seller, request, stock, gil, 0).error == "seller_balance_full");
}

namespace
{

using TradeItemKey = std::tuple<std::uint64_t, std::uint32_t, std::uint32_t, std::uint32_t>;

std::vector<TradeItemKey> NormalItemKeys(const bahamut::map::CharacterCore& character)
{
    std::vector<TradeItemKey> keys;
    const auto*               package = FindCharacterItemPackage(character, bahamut::map::kCharacterItemPackageNormal);
    if (package != nullptr)
    {
        for (const bahamut::map::CharacterInventoryItem& item : package->items)
        {
            keys.emplace_back(item.serverItemId, item.itemId, item.quantity, static_cast<std::uint32_t>(item.quality));
        }
    }
    std::ranges::sort(keys);
    return keys;
}

std::vector<TradeItemKey> SavedNormalItemKeys(std::uint32_t characterId)
{
    const auto loaded = bahamut::map::LoadCharacterCore(characterId);
    REQUIRE(loaded.Succeeded());
    REQUIRE(loaded.character.has_value());
    return NormalItemKeys(*loaded.character);
}

// Two persisted traders with an accepted one-for-one offer, ready to settle.
struct LostSaveReplyTradeFixture
{
    static constexpr std::uint64_t relation = 0x8000000000000043ULL;

    bahamut::tests::harness::ScopedCharacterInterfaceDatabase dbInterface{ MakeCharacterWithTwoNormalItems() };
    bahamut::map::ZoneRegistry                                zones = MakeZoneRegistry();
    bahamut::map::SeededMapRuntime                            runtime{ zones };
    std::vector<TradeItemKey>                                 hostBefore;
    std::vector<TradeItemKey>                                 guestBefore;

    LostSaveReplyTradeFixture()
    {
        bahamut::map::CharacterCore guest = MakeCharacterWithTwoNormalItems();
        guest.id                          = 0x200;
        dbInterface.db.AddCharacter(std::move(guest));
        for (const std::uint32_t id : { 0x100U, 0x200U })
        {
            const auto begin = runtime.ProcessSessionBegin(bahamut::ipc::SessionBegin{ id, true });
            REQUIRE(begin.Succeeded());
            REQUIRE(runtime.Sessions().GetSession(id) != nullptr);
            REQUIRE(runtime.Sessions().GetSession(id)->character.has_value());
        }
        hostBefore  = SavedNormalItemKeys(0x100);
        guestBefore = SavedNormalItemKeys(0x200);
        REQUIRE(NormalItemKeys(*runtime.Sessions().GetSession(0x100)->character) == hostBefore);
        REQUIRE(NormalItemKeys(*runtime.Sessions().GetSession(0x200)->character) == guestBefore);

        REQUIRE(runtime.Inventory().StartTradeTransaction(relation, 0x100, 0x200).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
        Drain();
    }

    void Drain()
    {
        static_cast<void>(runtime.ProcessDrainPendingSends(0x100));
        static_cast<void>(runtime.ProcessDrainPendingSends(0x200));
    }

    [[nodiscard]] bahamut::map::MapSession& Session(std::uint32_t id)
    {
        bahamut::map::MapSession* session = runtime.Sessions().GetSession(id);
        REQUIRE(session != nullptr);
        REQUIRE(session->character.has_value());
        return *session;
    }

    [[nodiscard]] std::vector<TradeItemKey> Live(std::uint32_t id)
    {
        return NormalItemKeys(*Session(id).character);
    }

    [[nodiscard]] bool Held(std::uint32_t id)
    {
        return Session(id).airshipInventoryStatus == bahamut::map::AirshipInventoryStatus::CacheResyncRequired;
    }

    // Checks the failed reply left both traders held with their old live
    // inventories, no open trade, and no way to start another.
    void CheckHeldAfterFailure(const bahamut::map::EventRuntimeResult& failed)
    {
        REQUIRE_FALSE(failed.Succeeded());
        REQUIRE(failed.error == bahamut::map::EventRuntimeError::CharacterRepositoryFailed);
        CHECK(Held(0x100));
        CHECK(Held(0x200));
        CHECK_FALSE(runtime.Inventory().IsTrading(0x100));
        CHECK_FALSE(runtime.Inventory().IsTrading(0x200));
        CHECK(Live(0x100) == hostBefore);
        CHECK(Live(0x200) == guestBefore);
        for (const auto actorId : { 0x100U, 0x200U })
        {
            const auto* bag = FindCharacterItemPackage(*Session(actorId).character, bahamut::map::kCharacterItemPackageNormal);
            REQUIRE(bag != nullptr);
            CHECK(bag->tradeQuantities.empty());
        }
        CHECK(CountOpcode(failed.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1);
        CHECK_FALSE(ContainsOpcode(failed, bahamut::protocol::MapServerOpcode::InventoryListX01));
        CHECK_FALSE(ContainsOpcode(failed, bahamut::protocol::MapServerOpcode::InventoryListX08));
        CHECK_FALSE(runtime.Inventory().StartTradeTransaction(relation + 1, 0x100, 0x200).Succeeded());
        Drain();
    }
};

} // namespace

TEST_CASE("Trade lost save reply fences and reloads both participants", "[map][trade][database][map-runtime-trade]")
{
    LostSaveReplyTradeFixture fixture;

    SECTION("save applied but its reply lost reloads the traded rows")
    {
        fixture.dbInterface.db.onNextCommit([]
                                            {
                                            },
                                            true);
        fixture.CheckHeldAfterFailure(fixture.runtime.Inventory().CloseTradeTransaction(0x100));

        const auto hostSaved  = SavedNormalItemKeys(0x100);
        const auto guestSaved = SavedNormalItemKeys(0x200);
        REQUIRE(hostSaved != fixture.hostBefore);
        REQUIRE(guestSaved != fixture.guestBefore);

        const auto operationsBeforeReload = SavedItemChangeCalls(fixture.dbInterface.db).size();
        fixture.runtime.TickInventoryReload();
        CHECK_FALSE(fixture.Held(0x100));
        CHECK_FALSE(fixture.Held(0x200));
        CHECK(fixture.Live(0x100) == hostSaved);
        CHECK(fixture.Live(0x200) == guestSaved);
        for (const std::uint32_t id : { 0x100U, 0x200U })
        {
            const auto publication = fixture.runtime.ProcessDrainPendingSends(id);
            CHECK(CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryBeginChange) == 1U);
            CHECK(CountOpcode(publication.clientSends, bahamut::protocol::MapServerOpcode::InventoryEndChange) == 1U);
        }
        fixture.runtime.TickInventoryReload();
        CHECK(fixture.runtime.ProcessDrainPendingSends(0x100).clientSends.empty());
        CHECK(fixture.runtime.ProcessDrainPendingSends(0x200).clientSends.empty());
        CHECK(SavedItemChangeCalls(fixture.dbInterface.db).size() == operationsBeforeReload);
    }

    SECTION("save reply lost after a rollback reloads the pre-trade rows")
    {
        // The failed COMMIT is followed by the transaction's ROLLBACK, so the
        // rows stay as they were while the outcome is still unknown.
        fixture.dbInterface.db.onFailureOnce("COMMIT", 2013U);
        fixture.CheckHeldAfterFailure(fixture.runtime.Inventory().CloseTradeTransaction(0x100));

        REQUIRE(SavedNormalItemKeys(0x100) == fixture.hostBefore);
        REQUIRE(SavedNormalItemKeys(0x200) == fixture.guestBefore);
        fixture.runtime.TickInventoryReload();
        CHECK_FALSE(fixture.Held(0x100));
        CHECK_FALSE(fixture.Held(0x200));
        CHECK(fixture.Live(0x100) == fixture.hostBefore);
        CHECK(fixture.Live(0x200) == fixture.guestBefore);
    }

    SECTION("a lost save reply reserves a split instance id")
    {
        // The guest gives up its whole 6001 stack, so the half stack from the
        // host has nothing to join and takes a new instance id.
        const auto* guestNormal = FindCharacterItemPackage(*fixture.Session(0x200).character, bahamut::map::kCharacterItemPackageNormal);
        REQUIRE(guestNormal != nullptr);
        REQUIRE(guestNormal->items[0].itemId == 6001);
        REQUIRE(fixture.runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 0, guestNormal->items[0].quantity).Succeeded());
        REQUIRE(fixture.runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
        REQUIRE(fixture.runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
        fixture.Drain();

        const std::uint64_t unreserved = bahamut::map::NextRuntimeServerItemId(*fixture.Session(0x200).character);
        fixture.dbInterface.db.onNextCommit([]
                                            {
                                            },
                                            true);
        fixture.CheckHeldAfterFailure(fixture.runtime.Inventory().CloseTradeTransaction(0x100));

        std::vector<std::uint64_t> created;
        for (const TradeItemKey& saved : SavedNormalItemKeys(0x200))
        {
            const auto isOld = [&saved](const TradeItemKey& old)
            {
                return std::get<0>(old) == std::get<0>(saved);
            };
            if (std::ranges::none_of(fixture.guestBefore, isOld))
            {
                created.push_back(std::get<0>(saved));
            }
        }
        REQUIRE(created.size() == 1U);
        fixture.dbInterface.db.TrackServerItemIdForCleanup(0x200, created.front());
        REQUIRE(created.front() == unreserved);
        CHECK(bahamut::map::NextRuntimeServerItemId(*fixture.Session(0x200).character) != created.front());
        // Ids are allocated per character, so the giver reserves it as well.
        CHECK(fixture.Session(0x100).character->nextGeneratedServerItemIdFloor > created.front());
    }

    SECTION("a statement failure before COMMIT leaves no hold")
    {
        fixture.dbInterface.db.onFailureOnce(std::string(bahamut::map::kLockCharacterRowSql), 1U);
        const auto failed = fixture.runtime.Inventory().CloseTradeTransaction(0x100);
        REQUIRE_FALSE(failed.Succeeded());
        CHECK_FALSE(fixture.Held(0x100));
        CHECK_FALSE(fixture.Held(0x200));
        CHECK(fixture.Live(0x100) == fixture.hostBefore);
        CHECK(fixture.Live(0x200) == fixture.guestBefore);
        CHECK(SavedNormalItemKeys(0x100) == fixture.hostBefore);
    }

    SECTION("a trader who leaves before the resync writes no stale inventory")
    {
        fixture.dbInterface.db.onNextCommit([]
                                            {
                                            },
                                            true);
        fixture.CheckHeldAfterFailure(fixture.runtime.Inventory().CloseTradeTransaction(0x100));

        const auto hostSaved  = SavedNormalItemKeys(0x100);
        const auto guestSaved = SavedNormalItemKeys(0x200);
        REQUIRE(hostSaved != fixture.hostBefore);

        const auto operationsBeforeEnd = SavedItemChangeCalls(fixture.dbInterface.db).size();
        const auto ended               = fixture.runtime.ProcessSessionEnd(bahamut::ipc::SessionEnd{ 0x100, MakeDestination(0) });
        CHECK(ended.Succeeded());
        CHECK_FALSE(fixture.runtime.Sessions().Contains(0x100));
        CHECK(SavedItemChangeCalls(fixture.dbInterface.db).size() == operationsBeforeEnd);
        CHECK(SavedNormalItemKeys(0x100) == hostSaved);

        fixture.runtime.TickInventoryReload();
        CHECK_FALSE(fixture.Held(0x200));
        CHECK(fixture.Live(0x200) == guestSaved);
        CHECK(SavedNormalItemKeys(0x100) == hostSaved);
    }
}
