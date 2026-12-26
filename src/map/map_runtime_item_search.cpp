#include "map_runtime.h"

#include "actor/player_init.h"
#include "actor/system_actor_spawn.h"
#include "inventory/bazaar.h"
#include "inventory/retainer_storage.h"
#include "map_packet_processor.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x01d7_item_search_retainer_request.h"
#include "protocol/game/c2s/0x01d8_item_search_list_request.h"
#include "protocol/game/c2s/0x01d9_item_search_price_request.h"
#include "protocol/game/c2s/0x01da_item_search_history_request.h"
#include "protocol/game/c2s/0x01de_item_search_purchase_request.h"
#include "protocol/game/c2s/0x01df_item_search_text_request.h"
#include "protocol/game/s2c/0x018e_set_retainer_star.h"
#include "protocol/game/s2c/0x01d7_item_search_results_begin.h"
#include "protocol/game/s2c/0x01d8_item_search_results_body.h"
#include "protocol/game/s2c/0x01d9_item_search_results_end.h"
#include "protocol/game/s2c/0x01da_retainer_result_end.h"
#include "protocol/game/s2c/0x01db_retainer_result_body.h"
#include "protocol/game/s2c/0x01dc_retainer_result_update.h"
#include "protocol/game/s2c/0x01dd_retainer_search_history.h"
#include "protocol/game/s2c/0x01e1_item_search_close.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{
namespace
{

struct MarketSeller
{
    const MapSession* session       = nullptr;
    std::uint32_t     districtIndex = 0;
};

// True while the requester stands, alive, in the zone where a server script opened the search.
bool SearchOpen(const MapSession& requester)
{
    const auto opened = requester.localVars.find("itemSearchZone");
    return requester.character && requester.playerState != PlayerLifeState::KO && requester.character->parameters.hp != 0U &&
           opened != requester.localVars.end() && opened->second == requester.zoneId;
}

// The city selector of the requester's region, or 0.
// xivl-decomp:docs/net/item-search-market-districts.md#city-selector
std::uint32_t HomeCity(const ZoneRegistry& zones, const MapSession& requester)
{
    const ZoneDefinition* zone   = zones.GetZone(requester.zoneId);
    const std::uint32_t   region = zone ? zone->regionId : 0U;
    return region == 101 || region == 202   ? 202U
           : region == 103 || region == 204 ? 204U
           : region == 104 || region == 205 ? 205U
                                            : 0U;
}

// The one place that decides whose listings a search covers: players standing in
// the market wards of the requester's own city, under the district they entered by.
// The city scope is an unruled choice. Districts without a client name are left out.
std::vector<MarketSeller> MarketSellers(const MapSessionContainer& sessions, const ZoneRegistry& zones, const MapSession& requester, std::uint32_t city)
{
    const std::uint32_t       wardZone = city == 202   ? 134U
                                         : city == 204 ? 160U
                                         : city == 205 ? 180U
                                                       : 0U;
    std::vector<MarketSeller> sellers;
    if (!SearchOpen(requester) || wardZone == 0 || city != HomeCity(zones, requester))
    {
        return sellers;
    }
    auto ids = sessions.SessionIds();
    std::sort(ids.begin(), ids.end());
    for (const std::uint32_t id : ids)
    {
        const MapSession* session = sessions.GetSession(id);
        if (!session || !session->character || session->isLinkDead || !session->zoneInComplete || session->zoneId != wardZone ||
            session->character->currentPrivateArea || session->character->currentPrivateAreaType != 0)
        {
            continue;
        }
        const auto district = runtime_detail::FindNormalVar(session->character->vars, "marketDistrict");
        // The client has names for 19 districts and does not bound the index.
        if (district && district->value >= 1 && district->value <= 19)
        {
            sellers.push_back({ session, static_cast<std::uint32_t>(district->value - 1) });
        }
    }
    return sellers;
}

struct MarketListing
{
    std::uint32_t                     itemId          = 0;
    std::uint32_t                     sellerSessionId = 0;
    std::uint16_t                     slot            = 0;
    protocol::map::ItemSearchPriceRow row;
};

// The listings a buyer could purchase, mirroring PrepareBazaarPurchase.
std::vector<MarketListing> MarketListings(const MapSessionContainer& sessions, const ZoneRegistry& zones, const MapSession& requester, std::uint32_t city)
{
    std::vector<MarketListing> listings;
    for (const MarketSeller& seller : MarketSellers(sessions, zones, requester, city))
    {
        const CharacterCore& character = *seller.session->character;
        const auto*          package   = FindCharacterItemPackage(character, kCharacterItemPackageBazaar);
        if (!package)
        {
            continue;
        }
        for (std::size_t slot = 0; slot < package->items.size(); ++slot)
        {
            const auto& item = package->items[slot];
            if (!item.dealing || item.serverItemId == 0 || item.quantity == 0 || item.quality == 0)
            {
                continue;
            }
            const auto& dealing = *item.dealing;
            const auto  mode    = dealing.bazaarMode;
            if ((mode != kBazaarModeSingle && mode != kBazaarModeStack && mode != kBazaarModeLot) ||
                (mode == kBazaarModeSingle && item.quantity != 1) ||
                dealing.dealingTag != kBazaarDealingTag || dealing.dealingMode != kBazaarDealingMode ||
                dealing.dealingValue != 0 || dealing.dealingAttached1 != 0 || dealing.dealingAttached3 != 0)
            {
                continue;
            }
            // The client divides the listing price by the quantity for its unit price.
            const std::uint64_t price = std::uint64_t(dealing.dealingAttached2) * (mode == kBazaarModeStack ? item.quantity : 1U);
            constexpr auto      limit = static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
            if (price > limit || item.quantity > limit)
            {
                continue;
            }
            MarketListing listing;
            listing.itemId            = item.itemId;
            listing.sellerSessionId   = seller.session->sessionId;
            listing.slot              = static_cast<std::uint16_t>(slot);
            listing.row.listingId     = item.serverItemId;
            listing.row.itemId        = item.itemId;
            listing.row.districtIndex = seller.districtIndex;
            listing.row.price         = static_cast<std::int32_t>(price);
            listing.row.quantity      = static_cast<std::int32_t>(item.quantity);
            listing.row.setSale       = mode == kBazaarModeLot;
            listing.row.quality       = static_cast<std::uint8_t>(std::min<std::uint32_t>(item.quality, 255U));
            listing.row.sellerName    = character.name;
            listings.push_back(std::move(listing));
        }
    }
    return listings;
}

std::vector<std::uint32_t> DistinctItemIds(const std::vector<MarketListing>& listings)
{
    std::vector<std::uint32_t> ids;
    for (const auto& listing : listings)
    {
        ids.push_back(listing.itemId);
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

// Server policy: ASCII case-insensitive substring of the catalog's English name.
bool NameContains(std::string_view name, std::string_view text)
{
    const auto lower = [](char c)
    {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    return !text.empty() && std::search(name.begin(), name.end(), text.begin(), text.end(), [&](char a, char b)
                                        {
                                            return lower(a) == lower(b);
                                        }) != name.end();
}

bool Append(MapSessionPlan& plan, std::optional<protocol::SubPacket> packet)
{
    if (!packet)
    {
        plan.clientSends.clear();
        plan.error = MapSessionError::PacketBuildFailed;
        return false;
    }
    plan.clientSends.push_back(std::move(*packet));
    return true;
}

// Begin, rows of up to 64 items, end. An empty result still ends.
// The row's second value shows a caption above 1. Its meaning is not established, so it is 1.
void AppendItemList(MapSessionPlan& plan, std::uint32_t actorId, const std::vector<std::uint32_t>& itemIds)
{
    std::vector<protocol::map::ItemSearchResult> results;
    for (const std::uint32_t itemId : itemIds)
    {
        results.push_back({ itemId, 1 });
    }
    if (!Append(plan, protocol::map::BuildItemSearchResultsBeginPacket(actorId)))
    {
        return;
    }
    std::size_t offset = 0;
    do
    {
        if (!Append(plan, protocol::map::BuildItemSearchResultsBodyPacket(actorId, results, offset)))
        {
            return;
        }
        offset += protocol::map::kItemSearchResultsBodyCapacity;
    } while (offset < results.size());
    Append(plan, protocol::map::BuildItemSearchResultsEndPacket(actorId));
}

// The fee the client adds to its displayed price.
// xivl-decomp:docs/net/item-search-market-districts.md#direct-purchase-checks
std::uint32_t PurchaseFee(std::uint32_t price)
{
    return std::min(price / 20U, 4000U);
}

} // namespace

std::string MapRuntime::PurchaseFromItemSearch(std::uint32_t sessionId, const protocol::map::ItemSearchPurchaseRequest& request)
{
    if (!luaRuntime_ || outerGenericVars_)
    {
        return "unavailable";
    }
    // Catalog reads come first so no session pointer is held across them.
    const auto item  = luaRuntime_->FindItemData(request.itemId);
    const auto gil   = luaRuntime_->FindItemData(kGilItemId);
    auto*      buyer = sessions_.GetSession(sessionId);
    if (!item || !gil || !buyer || !buyer->character || !buyer->zoneInComplete || !AirshipInventoryReady(*buyer) || buyer->activeTradeTransaction)
    {
        return "unavailable";
    }

    // The echoed listing id only selects among the listings a search would show.
    const auto listings = MarketListings(sessions_, zoneRegistry_, *buyer, HomeCity(zoneRegistry_, *buyer));
    const auto listing  = std::find_if(listings.begin(), listings.end(), [&](const auto& value)
                                       {
                                          return value.row.listingId == request.listingId;
                                       });
    if (listing == listings.end() || listing->itemId != request.itemId || listing->row.price != request.price ||
        listing->row.quantity != request.listingQuantity || listing->row.setSale != request.setSale ||
        listing->row.quality != request.quality)
    {
        return "stale_listing";
    }
    const auto listed = static_cast<std::uint32_t>(listing->row.quantity);
    if (request.quantity == 0 || request.quantity > listed || (listing->row.setSale && request.quantity != listed))
    {
        return "invalid_quantity";
    }
    auto* seller = sessions_.GetSession(listing->sellerSessionId);
    if (!seller || !seller->character || seller == buyer || !AirshipInventoryReady(*seller) || seller->activeTradeTransaction)
    {
        return "unavailable";
    }

    const auto price = static_cast<std::uint32_t>(listing->row.price);
    const auto total = request.quantity == listed ? price : request.quantity * (price / listed);

    MapLuaBazaarPurchaseRequest purchase;
    purchase.sellerActorId = seller->character->id;
    purchase.packageId     = kCharacterItemPackageBazaar;
    purchase.slot          = listing->slot;
    purchase.quantity      = request.quantity;
    purchase.quotedTotal   = total;
    purchase.itemId        = request.itemId;
    const auto* zone       = zoneRegistry_.GetZone(seller->zoneId);
    auto        pending    = PrepareBazaarPurchase(*buyer->character, *seller->character, purchase, *item, *gil, BazaarTaxPercent(zone && (zone->isInn || zone->isWard)), PurchaseFee(total));
    if (!pending.pending)
    {
        return pending.error;
    }
    if ((buyer->synthesisTransaction && !buyer->synthesisTransaction->transaction.PreservesClaims(pending.buyerCopy)) ||
        (seller->synthesisTransaction && !seller->synthesisTransaction->transaction.PreservesClaims(pending.sellerCopy)))
    {
        return "unavailable";
    }

    BazaarPurchaseTransaction transaction;
    transaction.buyerBefore       = *buyer->character;
    transaction.sellerBefore      = *seller->character;
    transaction.buyerAfter        = pending.buyerCopy;
    transaction.sellerAfter       = pending.sellerCopy;
    transaction.buyerChanges      = pending.buyerChanges;
    transaction.sellerChanges     = pending.sellerChanges;
    transaction.listingInstanceId = pending.listing.serverItemId;
    transaction.quantity          = purchase.quantity;
    transaction.total             = total;

    const auto reserved                               = std::max(transaction.buyerAfter.nextGeneratedServerItemIdFloor, transaction.sellerAfter.nextGeneratedServerItemIdFloor);
    buyer->character->nextGeneratedServerItemIdFloor  = std::max(buyer->character->nextGeneratedServerItemIdFloor, reserved);
    seller->character->nextGeneratedServerItemIdFloor = std::max(seller->character->nextGeneratedServerItemIdFloor, reserved);
    const auto settled                                = Inventory().SettleBazaar(transaction,
                                                                                 { buyer->sessionId, buyer->registrationGeneration, buyer->worldRegistrationGeneration },
                                                                                 { seller->sessionId, seller->registrationGeneration, seller->worldRegistrationGeneration },
                                                                                 std::move(pending));
    return settled.applied ? std::string() : settled.error;
}

// Only a summoned retainer is an actor, and only its owner holds it.
// INFERRED: the star lasts until a new retainer search, the delisting of the
// item or the actor leaving, and a matching retainer spawned later gets it.
std::optional<protocol::SubPacket> MapRuntime::RetainerSearchStar(MapSession& session)
{
    if (session.retainerSearchItemId == 0 || !session.sentRetainerSpawn || !session.currentSpawnedRetainer)
    {
        return std::nullopt;
    }
    auto&      retainer = *session.currentSpawnedRetainer;
    const auto loaded   = LoadRetainerStorage(retainer.retainerId);
    // A failed read keeps this item's star. An earlier item's star still clears.
    if (!loaded.Succeeded() && retainer.searchStarItemId == session.retainerSearchItemId)
    {
        return std::nullopt;
    }
    bool listed = false;
    if (loaded.Succeeded())
    {
        if (const auto* bazaar = FindRetainerItemPackage(*loaded.storage, kCharacterItemPackageBazaar))
        {
            listed = std::any_of(bazaar->items.begin(), bazaar->items.end(), [&](const auto& item)
                                 {
                                     return item.itemId == session.retainerSearchItemId && item.quantity != 0 && item.dealing;
                                 });
        }
    }
    if (!listed && retainer.searchStarItemId == 0)
    {
        return std::nullopt;
    }
    auto packet = protocol::map::BuildSetRetainerStarPacket(retainer.actorId, listed);
    if (packet)
    {
        retainer.searchStarItemId = listed ? session.retainerSearchItemId : 0;
    }
    return packet;
}

std::optional<MapRuntimeResult> MapRuntime::ProcessItemSearchRequest(const protocol::SubPacket& packet)
{
    using Opcode      = protocol::MapClientOpcode;
    const auto opcode = static_cast<Opcode>(packet.GameOpcode().value_or(0));
    if (opcode != Opcode::ItemSearchListRequest && opcode != Opcode::ItemSearchTextRequest &&
        opcode != Opcode::ItemSearchPriceRequest && opcode != Opcode::ItemSearchHistoryRequest &&
        opcode != Opcode::ItemSearchPurchaseRequest && opcode != Opcode::ItemSearchRetainerRequest)
    {
        return std::nullopt;
    }

    const MapSession* session = sessions_.GetSession(packet.header.sourceId);
    MapSessionPlan    plan;
    plan.action    = MapSessionAction::ItemSearchRequested;
    plan.scope     = CaptureMapSessionScope(sessions_, packet.header.sourceId);
    const auto run = [&]
    {
        return RunPacketResult(WrapSessionPlan(packet.header.sourceId, std::move(plan)), packet.header.sourceId);
    };
    if (!session || !session->character)
    {
        plan.error = session ? MapSessionError::MissingCharacter : MapSessionError::MissingSession;
        return run();
    }
    plan.zoneId        = session->zoneId;
    const auto actorId = session->ActorId();
    const auto item    = [this](std::uint32_t itemId)
    {
        return luaRuntime_ ? luaRuntime_->FindItemData(itemId) : std::nullopt;
    };

    if (opcode == Opcode::ItemSearchRetainerRequest)
    {
        const auto request = protocol::map::ParseItemSearchRetainerRequestPacket(packet);
        if (!request || !item(request->itemId))
        {
            plan.error = MapSessionError::InvalidPacket;
            return run();
        }
        // No reply is known. The catalog read above can invalidate the session.
        if (auto* live = sessions_.GetSession(packet.header.sourceId); live && SearchOpen(*live))
        {
            live->retainerSearchItemId = request->itemId;
            if (auto star = RetainerSearchStar(*live))
            {
                plan.clientSends.push_back(std::move(*star));
            }
        }
    }
    else if (opcode == Opcode::ItemSearchListRequest)
    {
        const auto request = protocol::map::ParseItemSearchListRequestPacket(packet);
        if (!request)
        {
            plan.error = MapSessionError::InvalidPacket;
            return run();
        }
        // Only the three tailoring districts test the level.
        // xivl-client-scripts:docs/market-ward-item-category-and-bazaar-tax.md
        const bool testsLevel = request->districtIndex >= 6 && request->districtIndex <= 8;
        auto       itemIds    = DistinctItemIds(MarketListings(sessions_, zoneRegistry_, *session, request->city));
        std::erase_if(itemIds, [&](std::uint32_t itemId)
                      {
                          const auto data = item(itemId);
                          if (!data || request->itemKind == 0 || static_cast<std::uint32_t>(data->kind) != request->itemKind)
                          {
                              return true;
                          }
                          const auto level = static_cast<std::uint32_t>(data->equipmentLevel);
                          return testsLevel && (level < request->minimumLevel || level > request->maximumLevel);
                      });
        AppendItemList(plan, actorId, itemIds);
    }
    else if (opcode == Opcode::ItemSearchTextRequest)
    {
        const auto request = protocol::map::ParseItemSearchTextRequestPacket(packet);
        if (!request)
        {
            plan.error = MapSessionError::InvalidPacket;
            return run();
        }
        auto itemIds = DistinctItemIds(MarketListings(sessions_, zoneRegistry_, *session, request->city));
        std::erase_if(itemIds, [&](std::uint32_t itemId)
                      {
                          const auto data = item(itemId);
                          return !data || !NameContains(data->name, request->text);
                      });
        AppendItemList(plan, actorId, itemIds);
    }
    else if (opcode == Opcode::ItemSearchPriceRequest)
    {
        const auto request = protocol::map::ParseItemSearchPriceRequestPacket(packet);
        if (!request)
        {
            plan.error = MapSessionError::InvalidPacket;
            return run();
        }
        std::vector<protocol::map::ItemSearchPriceRow> rows;
        for (auto& listing : MarketListings(sessions_, zoneRegistry_, *session, request->city))
        {
            if (listing.itemId == request->itemId)
            {
                rows.push_back(std::move(listing.row));
            }
        }
        // Server policy: cheapest unit price first, which also picks the rows kept.
        std::stable_sort(rows.begin(), rows.end(), [](const auto& left, const auto& right)
                         {
                             return std::int64_t(left.price) * right.quantity < std::int64_t(right.price) * left.quantity;
                         });
        rows.resize(std::min(rows.size(), protocol::map::kItemSearchPriceRowLimit));

        // 0x01DA with 1 lets the client show the rows.
        if (!Append(plan, protocol::map::BuildRetainerResultEndPacket(actorId, true)))
        {
            return run();
        }
        const std::span<const protocol::map::ItemSearchPriceRow> all = rows;
        for (std::size_t offset = 0; offset < all.size(); offset += protocol::map::kItemSearchPriceRowsPerPacket)
        {
            const auto count = std::min(all.size() - offset, protocol::map::kItemSearchPriceRowsPerPacket);
            if (!Append(plan, protocol::map::BuildRetainerResultBodyPacket(actorId, all.subspan(offset, count))))
            {
                return run();
            }
        }
        Append(plan, protocol::map::BuildRetainerResultUpdatePacket(actorId));
    }
    else if (opcode == Opcode::ItemSearchPurchaseRequest)
    {
        const auto request = protocol::map::ParseItemSearchPurchaseRequestPacket(packet);
        if (!request)
        {
            plan.error = MapSessionError::InvalidPacket;
            return run();
        }
        const std::uint32_t sessionId = packet.header.sourceId;
        const std::string   error     = PurchaseFromItemSearch(sessionId, *request);
        // CALIBRATION: a refusal answers with the Bazaar trade refusal lines.
        // An unconfirmed save may have committed, so the inventory reload reports it.
        if (!error.empty() && error != "purchase_unknown")
        {
            const std::uint16_t textId  = error == "insufficient_gil" ? std::uint16_t{ 40252 }  // INSUFFICIENT_GIL
                                                                      : std::uint16_t{ 25111 }; // TRANSACTION_FAILED
            auto                message = SendGameMessage(sessionId, kWorldMasterActorId, kWorldMasterActorId, textId, protocol::map::kMessageTypeSystem);
            AppendPendingSessionSends(sessionId, std::move(message.clientSends));
        }
        // INFERRED: 0x01E1 ends every answer. The client arms no reply wait and closes
        // itself only in a private market area of the listing's district, which the
        // one market area type here never is.
        // xivl-decomp:docs/net/item-search-exchange.md#after-the-send
        auto close = protocol::map::BuildItemSearchClosePacket(actorId);
        if (!close)
        {
            plan.error = MapSessionError::PacketBuildFailed;
            return run();
        }
        AppendPendingSessionSends(sessionId, { std::move(*close) });
        // Drained here so the close follows the inventory updates.
        plan.clientSends = DrainPendingSessionSends(sessionId);
    }
    else
    {
        if (!protocol::map::ParseItemSearchHistoryRequestPacket(packet))
        {
            plan.error = MapSessionError::InvalidPacket;
            return run();
        }
        // No sale history is stored, so the reply carries no rows and ends the stream.
        Append(plan, protocol::map::BuildRetainerSearchHistoryPacket(actorId, true));
    }
    return run();
}

} // namespace bahamut::map
