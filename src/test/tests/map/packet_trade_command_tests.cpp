#include "client_session.h"
#include "harness/scoped_ipc_fixture.h"
#include "harness/starter_actions.h"
#include "harness/test_game_messages.h"
#include "map/map_runtime_inventory.h"
#include "map_lua_runtime_tests_common.h"
#include "map_runtime_tests_common.h"
#include "route/route_table.h"

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <string_view>

namespace
{
namespace lua_fixture = bahamut::test::map_lua_runtime;

void AdmitWorldPlayer(bahamut::world::WorldClientSessionRegistry& world,
                      const bahamut::world::RouteTable&           routes,
                      std::uint32_t                               id)
{
    std::vector<std::uint8_t> payload(0x20, 0);
    auto                      digits = std::to_string(id);
    digits.insert(digits.begin(), 12 - digits.size(), '0');
    std::copy(digits.begin(), digits.end(), payload.begin() + 4);
    const auto sessionFrame = bahamut::protocol::MakeDirectSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::ClientSubPacketType::SessionId), 0, payload);
    REQUIRE(sessionFrame.has_value());
    REQUIRE(world.ApplySessionId(*sessionFrame, bahamut::protocol::ConnectionType::Zone, 23001, routes).Succeeded());
}

std::vector<std::vector<std::uint8_t>> InventorySnapshot(const bahamut::map::MapSession& session)
{
    std::vector<std::vector<std::uint8_t>> snapshot;
    for (const auto& package : session.character->itemPackages)
    {
        const auto plan = bahamut::map::BuildFullItemPackagePlan(session.ActorId(), package, {});
        REQUIRE(plan.Succeeded());
        for (const auto& entry : plan.entries)
        {
            snapshot.push_back(entry.packet->payload);
        }
    }
    return snapshot;
}

} // namespace

TEST_CASE("production fixed trade abort and failed completion release exact World custody", "[map][lua][trade][ipc][packet-trade-command]")
{
    for (const auto scenario : { 0U, 1U, 2U, 3U, 4U, 5U })
    {
        INFO(scenario);
        const bool explicitCancel        = scenario == 2;
        const bool failedCompletion      = scenario == 3 || scenario == 4;
        auto       owner                 = MakeCharacterWithTwoNormalItems();
        owner.playTime                   = 1;
        auto other                       = owner;
        other.id                         = 0x200;
        other.name                       = "PacketTradePeer";
        auto                    ownerRow = bahamut::test::TestChar::Create(owner);
        auto                    otherRow = bahamut::test::TestChar::Create(other);
        auto                    zones    = MakeZoneRegistry();
        constexpr std::uint32_t command  = bahamut::map::kStaticActorIdBase | 0x000055F9U;
        const auto              actors   = bahamut::map::BuildStaticActors(
            std::vector<bahamut::map::StaticActorEntry>{ { command, "TradeExecuteCommand", bahamut::map::StaticActorKind::Command } });
        REQUIRE(actors.Succeeded());
        bahamut::lua::LuaHost           host(lua_fixture::ProjectScriptsRoot());
        bahamut::map::LuaHostMapRuntime lua(host, bahamut::map::BuildMapLuaStaticActorEntries(actors.actors), {});
        bahamut::map::SeededMapRuntime  runtime(zones, lua);
        REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
        REQUIRE(runtime.ProcessSessionBegin({ 0x200, true }).Succeeded());
        bahamut::tests::harness::ScopedMapEndpoint endpoint(runtime);
        static_cast<void>(endpoint.Attach(0x100));
        static_cast<void>(endpoint.Attach(0x200));
        auto* player = runtime.Sessions().GetSession(0x100);
        auto* peer   = runtime.Sessions().GetSession(0x200);
        REQUIRE(player != nullptr);
        REQUIRE(peer != nullptr);

        const auto routes = bahamut::world::BuildRouteTable(
            std::vector<bahamut::ServerZoneRecord>{ { 23001, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } } });
        REQUIRE(routes.Succeeded());
        bahamut::world::WorldClientSessionRegistry world;
        for (const auto id : { 0x100U, 0x200U, 0x300U })
        {
            AdmitWorldPlayer(world, *routes.table, id);
        }
        const auto offered = world.ApplyBackendTradeOffer({ 0x100, "", 0x200 });
        REQUIRE(offered.Succeeded());
        const auto relation = std::get<bahamut::ipc::TradeSync>(offered.backendSends.at(0).message).relationGroupId;
        REQUIRE(world.ApplyBackendTradeAccept({ 0x200, relation }).Succeeded());
        REQUIRE(runtime.Inventory().StartTradeTransaction(relation, 0x100, 0x200).Succeeded());
        REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
        if (scenario == 3)
        {
            auto& normal = peer->character->itemPackages.at(0);
            REQUIRE(normal.packageId == bahamut::map::kCharacterItemPackageNormal);
            normal.items.resize(*bahamut::map::GetCharacterItemPackageCapacity(normal.packageId));
            for (std::size_t i = 0; i < normal.items.size(); ++i)
            {
                normal.items[i].serverItemId = 100000 + i;
                normal.items[i].itemId       = 700000 + static_cast<std::uint32_t>(i);
                normal.items[i].quantity     = 1;
            }
        }
        REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
        REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
        const auto ownerBefore = InventorySnapshot(*player);
        const auto peerBefore  = InventorySnapshot(*peer);
        const auto start       = lua_fixture::BuildEventStartPacket(0x100, 0x100, command, 0x410, 0x510, 0, "commandContent", { 0x0F });
        REQUIRE(start.has_value());
        REQUIRE(lua_fixture::ProcessClientSubPacket(runtime, *start).Succeeded());
        const auto update = [&](const std::vector<std::uint8_t>& tail)
        {
            const auto packet = lua_fixture::BuildEventUpdatePacket(0x100, 0x100, 0x410, 0x510, 0, 0, tail);
            REQUIRE(packet.has_value());
            return *packet;
        };
        REQUIRE(lua_fixture::ProcessClientSubPacket(runtime, update({ 0x0F })).Succeeded());
        std::vector<std::uint8_t> reply;
        if (scenario == 1)
        {
            lua_fixture::AppendLuaNil(reply);
        }
        else
        {
            lua_fixture::AppendLuaBoolean(reply, explicitCancel || failedCompletion);
        }
        if (explicitCancel)
        {
            lua_fixture::AppendLuaNumber(reply, 11);
        }
        lua_fixture::AppendLuaEnd(reply);
        bahamut::db::testing::ScopedKeyedFakeDatabase noTransfer;
        if (scenario == 4)
        {
            noTransfer.db.onFailure(std::string(bahamut::map::kUpdateServerItemQuantitySql), 1064);
        }
        const auto relay = [&](const bahamut::protocol::SubPacket& packet)
        {
            const auto bytes = bahamut::protocol::SerializeSubPacket(packet);
            REQUIRE(bytes.has_value());
            auto stream = *bytes;
            if (scenario == 5)
            {
                const auto rejected = bahamut::protocol::MakeGameMessageSubPacket(
                    static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::EventUpdate), 0x100, {});
                REQUIRE(rejected.has_value());
                const auto rejectedBytes = bahamut::protocol::SerializeSubPacket(*rejected);
                REQUIRE(rejectedBytes.has_value());
                stream.insert(stream.end(), rejectedBytes->begin(), rejectedBytes->end());
            }
            endpoint.Pump(bahamut::map::CaptureMapSessionScope(runtime.Sessions(), 0x100), bahamut::ipc::ClientPacketRelay{ 0x100, stream });
        };
        relay(update(reply));
        if (explicitCancel || failedCompletion)
        {
            relay(update({ 0x0F }));
        }
        const auto peerSends = runtime.DrainPendingSessionSends(0x200);
        CHECK(bahamut::test::CountGameMessages(peerSends, scenario == 3 ? 25102 : 25040) == 1);
        CHECK(bahamut::test::CountGameMessages(peerSends, scenario == 3 ? 25040 : 25102) == 0);
        CHECK(bahamut::test::CountGameMessages(peerSends, 25041) == 0);
        std::vector<bahamut::ipc::TradeCancel> cancels;
        for (const auto& envelope : endpoint.TakePublished())
        {
            if (const auto* cancel = std::get_if<bahamut::ipc::TradeCancel>(&envelope.message))
            {
                cancels.push_back(*cancel);
            }
            else
            {
                REQUIRE(std::holds_alternative<bahamut::ipc::ClientBoundPackets>(envelope.message));
            }
        }
        REQUIRE(cancels.size() == 1);
        CHECK(cancels[0].sessionId == 0x100);
        CHECK(cancels[0].relationGroupId == relation);
        CHECK(InventorySnapshot(*player) == ownerBefore);
        CHECK(InventorySnapshot(*peer) == peerBefore);
        CHECK_FALSE(runtime.Inventory().GetTradeTransaction(0x100).has_value());
        CHECK_FALSE(runtime.Inventory().IsTradeAccepted(0x200));
        CHECK(world.ApplyBackendTradeOffer({ 0x300, "", 0x200 }).action != bahamut::world::WorldBackendSessionAction::TradeRelationCreated);
        const auto canceled = world.ApplyBackendTradeCancel(cancels[0]);
        REQUIRE(canceled.Succeeded());
        REQUIRE(canceled.backendSends.size() == 2);
        for (const auto& send : canceled.backendSends)
        {
            const auto& sync = std::get<bahamut::ipc::TradeSync>(send.message);
            CHECK(sync.cancel);
            CHECK(sync.relationGroupId == relation);
            endpoint.Pump(bahamut::map::CaptureMapSessionScope(runtime.Sessions(), sync.sessionId), sync);
        }
        CHECK_FALSE(runtime.Inventory().GetTradeTransaction(0x200).has_value());
        CHECK(world.ApplyBackendTradeOffer({ 0x300, "", 0x200 }).Succeeded());
        if (scenario != 4)
        {
            CHECK(noTransfer.db.calls.empty());
        }
        else
        {
            CHECK(std::any_of(noTransfer.db.calls.begin(), noTransfer.db.calls.end(), [](const auto& call)
                              {
                                  return call.query == "ROLLBACK";
                              }));
            CHECK(std::none_of(noTransfer.db.calls.begin(), noTransfer.db.calls.end(), [](const auto& call)
                               {
                                   return call.query == "COMMIT";
                               }));
        }
    }
}

TEST_CASE("movement cancellation during pending trade confirmation prevents settlement", "[map][lua][trade][packet-trade-command]")
{
    auto owner                       = MakeCharacterWithTwoNormalItems();
    owner.playTime                   = 1;
    auto other                       = owner;
    other.id                         = 0x200;
    other.name                       = "RangeTradePeer";
    auto                    ownerRow = bahamut::test::TestChar::Create(owner);
    auto                    otherRow = bahamut::test::TestChar::Create(other);
    auto                    zones    = MakeZoneRegistry();
    constexpr std::uint32_t command  = bahamut::map::kStaticActorIdBase | 24218U;
    const auto              actors   = bahamut::map::BuildStaticActors(
        std::vector<bahamut::map::StaticActorEntry>{ { command, "TradeExecuteCommand", bahamut::map::StaticActorKind::Command } });
    REQUIRE(actors.Succeeded());
    bahamut::lua::LuaHost           host(lua_fixture::ProjectScriptsRoot());
    bahamut::map::LuaHostMapRuntime lua(host, bahamut::map::BuildMapLuaStaticActorEntries(actors.actors), {});
    bahamut::map::SeededMapRuntime  runtime(zones, lua);
    REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, 0x200));
    constexpr std::uint64_t relation = 0x8000000000000042ULL;
    REQUIRE(runtime.Inventory().StartTradeTransaction(relation, 0x100, 0x200).Succeeded());
    REQUIRE(runtime.Inventory().AddTradeItem(0x100, 0, bahamut::map::kCharacterItemPackageNormal, 0, 1).Succeeded());
    REQUIRE(runtime.Inventory().AddTradeItem(0x200, 0, bahamut::map::kCharacterItemPackageNormal, 1, 1).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x100, true).Succeeded());
    REQUIRE(runtime.Inventory().AcceptTrade(0x200, true).Succeeded());
    for (const auto id : { 0x100U, 0x200U })
    {
        const auto start = lua_fixture::BuildEventStartPacket(id, id, command, 0x410, 0x510, 0, "commandContent", { 0x0F });
        REQUIRE(start.has_value());
        REQUIRE(lua_fixture::ProcessClientSubPacket(runtime, *start).Succeeded());
        const auto update = lua_fixture::BuildEventUpdatePacket(id, id, 0x410, 0x510, 0, 0, { 0x0F });
        REQUIRE(update.has_value());
        REQUIRE(lua_fixture::ProcessClientSubPacket(runtime, *update).Succeeded());
        REQUIRE(runtime.Sessions().GetSession(id)->eventCoroutineWait.has_value());
        static_cast<void>(runtime.DrainPendingSessionSends(id));
    }
    const auto                                    ownerBefore = InventorySnapshot(*runtime.Sessions().GetSession(0x100));
    const auto                                    peerBefore  = InventorySnapshot(*runtime.Sessions().GetSession(0x200));
    bahamut::db::testing::ScopedKeyedFakeDatabase noSettlement;
    const auto                                    move = BuildPositionUpdatePacket(0x100, 6.0F, 0.0F, 0.0F, 0.0F, 2);
    REQUIRE(move.has_value());
    const auto canceled = lua_fixture::ProcessClientSubPacket(runtime, *move);
    REQUIRE(canceled.Succeeded());
    REQUIRE(canceled.terminalTradeCancels.size() == 1);
    CHECK(canceled.terminalTradeCancels[0].relationGroupId == relation);
    std::vector<std::uint8_t> confirm;
    lua_fixture::AppendLuaBoolean(confirm, true);
    lua_fixture::AppendLuaNumber(confirm, 12);
    lua_fixture::AppendLuaEnd(confirm);
    for (const auto id : { 0x100U, 0x200U })
    {
        CHECK_FALSE(runtime.Inventory().IsTrading(id));
        CHECK_FALSE(runtime.Sessions().GetSession(id)->eventCoroutineWait.has_value());
        CHECK(runtime.Sessions().GetSession(id)->currentEventOwner == 0);
        const auto lateConfirm = lua_fixture::BuildEventUpdatePacket(id, id, 0x410, 0x510, 0, 0, confirm);
        REQUIRE(lateConfirm.has_value());
        static_cast<void>(lua_fixture::ProcessClientSubPacket(runtime, *lateConfirm));
        CHECK(runtime.Inventory().CloseTradeTransaction(id).clientSends.empty());
    }
    CHECK(InventorySnapshot(*runtime.Sessions().GetSession(0x100)) == ownerBefore);
    CHECK(InventorySnapshot(*runtime.Sessions().GetSession(0x200)) == peerBefore);
    CHECK(noSettlement.db.calls.empty());
}

TEST_CASE("failed Lua batches do not dispatch unrelated backend requests", "[map][trade][ipc][packet-trade-command]")
{
    auto              row   = bahamut::test::TestChar::Create(MakeCharacter());
    auto              zones = MakeZoneRegistry();
    FakeMapLuaRuntime lua;
    lua.eventHookExecuted = true;
    bahamut::map::MapLuaRuntimeAction invite;
    invite.kind               = bahamut::map::MapLuaRuntimeActionKind::WorldManagerRequestTradeOffer;
    invite.tradeTargetActorId = 0x200;
    bahamut::map::MapLuaRuntimeAction fail;
    fail.kind               = bahamut::map::MapLuaRuntimeActionKind::SpawnRetainer;
    fail.actorId            = 0;
    lua.eventRuntimeActions = { invite, fail };
    bahamut::map::SeededMapRuntime runtime(zones, lua);
    REQUIRE(runtime.ProcessSessionBegin({ 0x100, true }).Succeeded());
    bahamut::tests::harness::ScopedMapEndpoint endpoint(runtime);
    const auto                                 scope = endpoint.Attach(0x100);
    const auto                                 start = BuildEventStartPacket(0x100, 0x100, kEventOwnerActorId, 0x410, 0x510, 2, "talkDefault", { 0x0F });
    REQUIRE(start.has_value());
    const auto bytes = bahamut::protocol::SerializeSubPacket(*start);
    REQUIRE(bytes.has_value());
    endpoint.Pump(scope, bahamut::ipc::ClientPacketRelay{ 0x100, *bytes });
    const auto published = endpoint.TakePublished();
    REQUIRE(published.size() == 1);
    CHECK(published.front().scope == scope);
    CHECK(std::holds_alternative<bahamut::ipc::ClientBoundPackets>(published.front().message));
}

TEST_CASE("failed Lua batch forwards terminal trade cancel for another session", "[map][trade][ipc][packet-trade-command]")
{
    std::vector<bahamut::test::TestChar> rows;
    auto                                 zones = MakeZoneRegistry();
    FakeMapLuaRuntime                    lua;
    bahamut::map::SeededMapRuntime       runtime(zones, lua);
    for (const auto id : { 0x100U, 0x200U, 0x300U })
    {
        auto character = MakeCharacterWithTwoNormalItems();
        character.id   = id;
        rows.push_back(bahamut::test::TestChar::Create(std::move(character)));
        REQUIRE(runtime.ProcessSessionBegin({ id, true }).Succeeded());
        const auto login = BuildLanguageCodePacket(id, 1);
        const auto ack   = BuildZoneInCompletePacket(id, 1, 0);
        REQUIRE(login.has_value());
        REQUIRE(ack.has_value());
        REQUIRE(ProcessClientPacket(runtime, *login).Succeeded());
        REQUIRE(ProcessClientPacket(runtime, *ack).Succeeded());
    }
    const auto routes = bahamut::world::BuildRouteTable(
        std::vector<bahamut::ServerZoneRecord>{ { 23001, bahamut::ZoneEndpoint{ "127.0.0.1", 1989 } } });
    REQUIRE(routes.Succeeded());
    bahamut::world::WorldClientSessionRegistry world;
    for (const auto id : { 0x100U, 0x200U, 0x300U })
    {
        AdmitWorldPlayer(world, *routes.table, id);
    }
    const auto offered = world.ApplyBackendTradeOffer({ 0x100, "", 0x200 });
    REQUIRE(offered.Succeeded());
    const auto relation = std::get<bahamut::ipc::TradeSync>(offered.backendSends.at(0).message).relationGroupId;
    REQUIRE(world.ApplyBackendTradeAccept({ 0x200, relation }).Succeeded());
    REQUIRE(runtime.Inventory().StartTradeTransaction(relation, 0x100, 0x200).Succeeded());
    const auto ownBefore  = InventorySnapshot(*runtime.Sessions().GetSession(0x100));
    const auto peerBefore = InventorySnapshot(*runtime.Sessions().GetSession(0x200));

    bahamut::map::MapLuaRuntimeAction move;
    move.kind                = bahamut::map::MapLuaRuntimeActionKind::WorldManagerDoPlayerMoveInZone;
    move.actorId             = 0x100;
    move.destinationPosition = { 6.0, 0.0, 0.0, 0.0 };
    bahamut::map::MapLuaRuntimeAction fail;
    fail.kind               = bahamut::map::MapLuaRuntimeActionKind::SpawnRetainer;
    fail.actorId            = 0;
    lua.eventRuntimeActions = { move, fail };
    bahamut::tests::harness::ScopedMapEndpoint endpoint(runtime);
    for (const auto id : { 0x100U, 0x200U, 0x300U })
    {
        static_cast<void>(endpoint.Attach(id));
    }
    const auto start = BuildEventStartPacket(0x300, 0x300, kEventOwnerActorId, 0x410, 0x510, 2, "talkDefault", { 0x0F });
    REQUIRE(start.has_value());
    const auto bytes = bahamut::protocol::SerializeSubPacket(*start);
    REQUIRE(bytes.has_value());
    bahamut::db::testing::ScopedKeyedFakeDatabase noSettlement;
    endpoint.Pump(bahamut::map::CaptureMapSessionScope(runtime.Sessions(), 0x300), bahamut::ipc::ClientPacketRelay{ 0x300, *bytes });
    CHECK(runtime.Sessions().GetSession(0x100)->character->position.x == 6.0);
    CHECK_FALSE(runtime.Inventory().IsTrading(0x100));
    CHECK_FALSE(runtime.Inventory().IsTrading(0x200));
    CHECK(InventorySnapshot(*runtime.Sessions().GetSession(0x100)) == ownBefore);
    CHECK(InventorySnapshot(*runtime.Sessions().GetSession(0x200)) == peerBefore);
    std::vector<bahamut::ipc::TradeCancel> cancels;
    for (const auto& envelope : endpoint.TakePublished())
    {
        if (const auto* cancel = std::get_if<bahamut::ipc::TradeCancel>(&envelope.message))
        {
            cancels.push_back(*cancel);
        }
        else
        {
            CHECK(std::holds_alternative<bahamut::ipc::ClientBoundPackets>(envelope.message));
        }
    }
    REQUIRE(cancels.size() == 1);
    CHECK(cancels[0].sessionId == 0x100);
    CHECK(cancels[0].relationGroupId == relation);
    CHECK(world.ApplyBackendTradeCancel(cancels[0]).Succeeded());
    CHECK(world.ApplyBackendTradeOffer({ 0x300, "", 0x200 }).Succeeded());
    CHECK(noSettlement.db.calls.empty());
}

TEST_CASE("trade tray answers a refused selection with cantset and keeps polling", "[map][lua][trade][packet-trade-command]")
{
    struct Selection
    {
        std::int32_t  operation;
        std::uint8_t  package;
        std::int32_t  quantity;
        std::uint32_t expectedItemId;
    };

    enum class Source
    {
        Own,
        PeerReference,
        SynthesisClaim,
        Damaged,
    };

    const auto carries = [](const std::vector<bahamut::protocol::SubPacket>& sends, std::string_view text)
    {
        return std::any_of(sends.begin(), sends.end(), [text](const auto& packet)
                           {
                               return HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction) &&
                                      std::search(packet.payload.begin(), packet.payload.end(), text.begin(), text.end()) != packet.payload.end();
                           });
    };

    constexpr std::uint32_t peerId = 0x200;
    const std::array        selections{
        Selection{ 3, static_cast<std::uint8_t>(bahamut::map::kCharacterItemPackageNormal), 1, 6001 },
        Selection{ 4, static_cast<std::uint8_t>(bahamut::map::kCharacterItemPackageCurrencyCrystals), 100, 1000001 },
    };

    for (const auto& selection : selections)
    {
        for (const auto source : { Source::Own, Source::PeerReference, Source::SynthesisClaim, Source::Damaged })
        {
            // Gil has no condition.
            if (source == Source::Damaged && selection.operation != 3)
            {
                continue;
            }
            INFO("operation " << selection.operation << " source " << static_cast<int>(source));
            auto owner     = MakeCharacterWithTwoNormalItems();
            owner.playTime = 1;
            for (auto& package : owner.itemPackages)
            {
                if (package.packageId == bahamut::map::kCharacterItemPackageCurrencyCrystals)
                {
                    package.items.clear();
                    package.items.push_back({ 7001, 1000001, 100, 1 });
                }
            }
            auto other = owner;
            other.id   = peerId;
            other.name = "ItemRefTradePeer";
            std::vector<bahamut::map::MapLuaItemEntry> catalog;
            if (source == Source::Damaged)
            {
                for (auto& package : owner.itemPackages)
                {
                    if (package.packageId == bahamut::map::kCharacterItemPackageNormal)
                    {
                        package.items[0].modifiers = bahamut::map::CharacterItemModifiers{ .durability = 50 };
                    }
                }
                catalog.push_back({ .itemId = 6001, .durability = 100 });
            }
            auto                    ownerRow = bahamut::test::TestChar::Create(owner);
            auto                    otherRow = bahamut::test::TestChar::Create(other);
            auto                    zones    = MakeZoneRegistry();
            constexpr std::uint32_t command  = bahamut::map::kStaticActorIdBase | 0x000055F9U;
            const auto              actors   = bahamut::map::BuildStaticActors(
                std::vector<bahamut::map::StaticActorEntry>{ { command, "TradeExecuteCommand", bahamut::map::StaticActorKind::Command } });
            REQUIRE(actors.Succeeded());
            bahamut::lua::LuaHost           host(lua_fixture::ProjectScriptsRoot());
            bahamut::map::LuaHostMapRuntime lua(host, bahamut::map::BuildMapLuaStaticActorEntries(actors.actors), {}, catalog);
            bahamut::map::SeededMapRuntime  runtime(zones, lua);
            REQUIRE(EstablishPeerVisibilityPair(runtime, 0x100, peerId));
            REQUIRE(runtime.Inventory().StartTradeTransaction(0x8000000000000042ULL, 0x100, peerId).Succeeded());

            if (source == Source::SynthesisClaim)
            {
                auto* session = runtime.Sessions().GetSession(0x100);
                // The offered row is material, so the equipped tool is the other item.
                session->character->parameters.mainSkill    = bahamut::ClassId::Crp;
                session->character->activeEquipment.classId = bahamut::ClassId::Crp;
                session->character->activeEquipment.entries = { { 0, 5002, 6002, 1 } };
                bahamut::map::MapLuaRecipeEntry recipe;
                recipe.id               = 1;
                recipe.resultItemId     = 7001;
                recipe.resultQuantity   = 1;
                recipe.job              = "CRP";
                recipe.materials[0]     = 6001;
                recipe.crystalId1       = 1000001;
                recipe.crystalQuantity1 = 1;
                const std::array debits = {
                    bahamut::map::crafting::SynthesisIngredient{ true, bahamut::map::kCharacterItemPackageNormal, 6001, 1, 1, 0, 5001 },
                    bahamut::map::crafting::SynthesisIngredient{ false, bahamut::map::kCharacterItemPackageCurrencyCrystals, 1000001, 1, 1 },
                };
                auto transaction = bahamut::map::crafting::SynthesisTransaction::Begin(*session->character, recipe, debits, 0);
                REQUIRE(transaction.has_value());
                session->synthesisTransaction = bahamut::map::MapSynthesisTransaction{ std::move(*transaction), session->registrationGeneration, 0, 2, "commandForced" };
            }

            const auto start = lua_fixture::BuildEventStartPacket(0x100, 0x100, command, 0x410, 0x510, 0, "commandContent", { 0x0F });
            REQUIRE(start.has_value());
            REQUIRE(lua_fixture::ProcessClientSubPacket(runtime, *start).Succeeded());
            const auto open = lua_fixture::BuildEventUpdatePacket(0x100, 0x100, 0x410, 0x510, 0, 0, { 0x0F });
            REQUIRE(open.has_value());
            REQUIRE(lua_fixture::ProcessClientSubPacket(runtime, *open).Succeeded());

            // widgetOpen, operation, tradeSlot, ItemRef, quantity.
            const std::uint32_t       referencedActor = source == Source::PeerReference ? peerId : 0x100U;
            std::vector<std::uint8_t> reply;
            lua_fixture::AppendLuaBoolean(reply, true);
            lua_fixture::AppendLuaNumber(reply, selection.operation);
            lua_fixture::AppendLuaNumber(reply, 1);
            reply.push_back(0x07);
            for (const int shift : { 24, 16, 8, 0 })
            {
                reply.push_back(static_cast<std::uint8_t>((referencedActor >> shift) & 0xFFU));
            }
            reply.push_back(0);
            reply.push_back(0);
            reply.push_back(selection.package);
            lua_fixture::AppendLuaNumber(reply, selection.quantity);
            lua_fixture::AppendLuaEnd(reply);
            const auto selectionPacket = lua_fixture::BuildEventUpdatePacket(0x100, 0x100, 0x410, 0x510, 0, 0, reply);
            REQUIRE(selectionPacket.has_value());
            const auto answered = lua_fixture::ProcessClientSubPacket(runtime, *selectionPacket);
            CHECK(answered.Succeeded());
            CHECK(carries(answered.clientSends, "processTradeCommandReply"));
            CHECK(carries(answered.clientSends, "cantset") == (source != Source::Own));
            CHECK(bahamut::test::CountGameMessages(answered.clientSends, 25199) == (source == Source::Damaged ? 1U : 0U));

            const auto trade = runtime.Inventory().GetTradeTransaction(0x100);
            REQUIRE(trade.has_value());
            REQUIRE(trade->offeringPackage.slots[0].has_value() == (source == Source::Own));
            if (source == Source::Own)
            {
                CHECK(trade->offeringPackage.slots[0]->item.itemId == selection.expectedItemId);
            }

            // The reply's acknowledgment lets the tray poll again.
            REQUIRE(runtime.Sessions().GetSession(0x100)->eventCoroutineWait.has_value());
            REQUIRE(lua_fixture::ProcessClientSubPacket(runtime, *open).Succeeded());
            runtime.TickEventCoroutines(1000);
            runtime.TickEventCoroutines(2500);
            CHECK(carries(runtime.DrainPendingSessionSends(0x100), "processUpdateTradeCommandTrayData"));
        }
    }
}
