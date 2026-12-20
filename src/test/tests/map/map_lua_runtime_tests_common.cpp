#include "map_lua_runtime_tests_common.h"

#include "fixtures/mob_part_rules.h"
#include "harness/test_application.h"

#include <bit>
#include <stdexcept>

namespace bahamut::test::map_lua_runtime
{

bahamut::map::MapRuntimeResult ProcessClientSubPacket(
    bahamut::map::MapRuntime&           runtime,
    const bahamut::protocol::SubPacket& subPacket)
{
    std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(subPacket);
    if (!bytes.has_value())
    {
        return bahamut::map::MapRuntimeResult{};
    }

    return runtime.ProcessClientPacketStream(*bytes);
}

bool NearlyEqual(double left, double right)
{
    const double diff = left > right ? left - right : right - left;
    return diff < 0.0001;
}

std::filesystem::path ScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime";
}

const bahamut::map::MobSpawnPoints& ProductionMobSpawnPoints()
{
    return bahamut::test::ProductionMobSpawnPoints();
}

std::filesystem::path PreloadFixtureRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "preload";
}

std::filesystem::path CommandScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_command";
}

SingleCommandRuntimeBuilder::SingleCommandRuntimeBuilder(
    std::filesystem::path scriptsRoot, std::uint32_t actorId, const char* commandName)
: host(std::move(scriptsRoot))
, commandActorId(actorId)
, staticActorEntries{ { commandActorId, commandName, bahamut::map::StaticActorKind::Command } }
, staticActors(bahamut::map::BuildStaticActors(staticActorEntries))
{
}

bahamut::map::LuaHostMapRuntime SingleCommandRuntimeBuilder::BuildRuntime()
{
    return bahamut::map::LuaHostMapRuntime(
        host, bahamut::map::BuildMapLuaStaticActorEntries(staticActors.actors), {});
}

const std::vector<bahamut::map::MapLuaStaticActorEntry>& ProjectStaticActors()
{
    static const std::vector<bahamut::map::MapLuaStaticActorEntry> actors = []
    {
        bahamut::map::StaticActorsBuildResult catalog =
            bahamut::map::LoadStaticActorsManifest(
                bahamut::map::ResolveDefaultStaticActorsManifestPath());
        if (!catalog.Succeeded())
        {
            throw std::runtime_error("map Lua tests could not load the static actor catalog");
        }

        return bahamut::map::BuildMapLuaStaticActorEntries(catalog.actors);
    }();
    return actors;
}

void AppendLuaNumber(std::vector<std::uint8_t>& bytes, std::int32_t value)
{
    bytes.push_back(0x00);
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void AppendLuaBoolean(std::vector<std::uint8_t>& bytes, bool value)
{
    bytes.push_back(value ? 0x03 : 0x04);
}

void AppendLuaUInt32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(0x00);
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void AppendLuaStringParam(std::vector<std::uint8_t>& bytes, std::string_view value)
{
    bytes.push_back(0x02);
    bytes.insert(bytes.end(), value.begin(), value.end());
    bytes.push_back(0);
}

void AppendLuaNil(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(0x05);
}

void AppendLuaEnd(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(0x0F);
}

[[nodiscard]] bool PayloadContainsString(
    const bahamut::protocol::SubPacket& packet,
    std::string_view                    value)
{
    if (value.empty() || packet.payload.size() < value.size())
    {
        return false;
    }

    return std::search(
               packet.payload.begin(),
               packet.payload.end(),
               value.begin(),
               value.end()) != packet.payload.end();
}

std::uint8_t ReadUInt8At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return payload[offset];
}

std::uint64_t ReadUInt64At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return static_cast<std::uint64_t>(ReadUInt32At(payload, offset)) | (static_cast<std::uint64_t>(ReadUInt32At(payload, offset + 4)) << 32);
}

float ReadFloat32At(const std::vector<std::uint8_t>& payload, std::size_t offset)
{
    return std::bit_cast<float>(ReadUInt32At(payload, offset));
}

[[nodiscard]] bool ContainsRunEventFunction(
    const bahamut::map::MapRuntimeResult& result,
    std::string_view                      functionName)
{
    return std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [functionName](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, bahamut::protocol::MapServerOpcode::RunEventFunction) && PayloadContainsString(packet, functionName);
        });
}

[[nodiscard]] bool ContainsOpcode(
    const bahamut::map::MapRuntimeResult& result,
    bahamut::protocol::MapServerOpcode    opcode)
{
    return std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [opcode](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, opcode);
        });
}

[[nodiscard]] bool ContainsOpcodeWithString(
    const bahamut::map::MapRuntimeResult& result,
    bahamut::protocol::MapServerOpcode    opcode,
    std::string_view                      value)
{
    return std::any_of(
        result.clientSends.begin(),
        result.clientSends.end(),
        [opcode, value](const bahamut::protocol::SubPacket& packet)
        {
            return HasOpcode(packet, opcode) && PayloadContainsString(packet, value);
        });
}

std::vector<bahamut::lua::LuaCallbackArgument> ToLuaCallbackArguments(
    const std::vector<bahamut::map::MapLuaRuntimeActionArgument>& arguments)
{
    std::vector<bahamut::lua::LuaCallbackArgument> result;
    result.reserve(arguments.size());
    for (const bahamut::map::MapLuaRuntimeActionArgument& argument : arguments)
    {
        switch (argument.type)
        {
            case bahamut::map::MapLuaRuntimeActionArgumentType::Nil:
                result.push_back(bahamut::lua::LuaCallbackArgument::Nil());
                break;
            case bahamut::map::MapLuaRuntimeActionArgumentType::Boolean:
                result.push_back(bahamut::lua::LuaCallbackArgument::Boolean(argument.boolValue));
                break;
            case bahamut::map::MapLuaRuntimeActionArgumentType::Number:
                result.push_back(bahamut::lua::LuaCallbackArgument::Number(argument.numberValue));
                break;
            case bahamut::map::MapLuaRuntimeActionArgumentType::String:
                result.push_back(bahamut::lua::LuaCallbackArgument::String(argument.stringValue));
                break;
            case bahamut::map::MapLuaRuntimeActionArgumentType::ActorId:
                result.push_back(bahamut::lua::LuaCallbackArgument::Table(
                    { bahamut::lua::LuaCallbackTableField::Number(
                        "actorId",
                        static_cast<double>(argument.actorId)) },
                    {}));
                break;
            case bahamut::map::MapLuaRuntimeActionArgumentType::ItemRef:
                result.push_back(bahamut::lua::LuaCallbackArgument::ItemRef(
                    argument.actorId,
                    argument.itemRefUnknown,
                    argument.itemRefSlot,
                    argument.itemRefPackageId));
                break;
            case bahamut::map::MapLuaRuntimeActionArgumentType::ItemOffer:
                result.push_back(bahamut::lua::LuaCallbackArgument::Table(
                    { bahamut::lua::LuaCallbackTableField::Number(
                          "actorId",
                          static_cast<double>(argument.actorId)),
                      bahamut::lua::LuaCallbackTableField::Number(
                          "offerSlot",
                          static_cast<double>(argument.offerSlot)),
                      bahamut::lua::LuaCallbackTableField::Number(
                          "offerPackageId",
                          static_cast<double>(argument.offerPackageId)),
                      bahamut::lua::LuaCallbackTableField::Number(
                          "unknown1",
                          static_cast<double>(argument.offerUnknown1)),
                      bahamut::lua::LuaCallbackTableField::Number(
                          "seekSlot",
                          static_cast<double>(argument.seekSlot)),
                      bahamut::lua::LuaCallbackTableField::Number(
                          "seekPackageId",
                          static_cast<double>(argument.seekPackageId)),
                      bahamut::lua::LuaCallbackTableField::Number(
                          "unknown2",
                          static_cast<double>(argument.seekUnknown2)) },
                    {}));
                break;
            case bahamut::map::MapLuaRuntimeActionArgumentType::Type9:
                result.push_back(bahamut::lua::LuaCallbackArgument::Table(
                    { bahamut::lua::LuaCallbackTableField::Number(
                          "item1",
                          static_cast<double>(argument.type9Item1)),
                      bahamut::lua::LuaCallbackTableField::Number(
                          "item2",
                          static_cast<double>(argument.type9Item2)) },
                    {}));
                break;
        }
    }

    return result;
}

std::filesystem::path ShopSalesmanScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_shop_salesman";
}

std::filesystem::path ProjectScriptsRoot()
{
    return std::filesystem::current_path() / "scripts";
}

void EnsureLoadedItemPackages(bahamut::map::CharacterCore& character)
{
    for (const std::uint16_t packageId : bahamut::map::kCharacterLoadedItemPackages)
    {
        const bool present = std::any_of(
            character.itemPackages.begin(), character.itemPackages.end(), [packageId](const bahamut::map::CharacterItemPackage& package)
            {
                return package.packageId == packageId;
            });
        if (!present)
        {
            bahamut::map::CharacterItemPackage package;
            package.packageId = packageId;
            character.itemPackages.push_back(std::move(package));
        }
    }
}

bahamut::map::MapSession MakeSession()
{
    LoadShippedMobPartRules();
    bahamut::map::MapSession session;
    session.sessionId = 0x100;
    session.zoneId    = 23001;

    bahamut::map::CharacterCore character;
    character.id                   = 0x100;
    character.name                 = "Aldric";
    character.currentZoneId        = 23001;
    character.initialTown          = 2;
    character.playTime             = 900;
    character.tribe                = 2;
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    character.statusEffects.push_back({ 223129, 30, 42, 3000, 2, 7 });
    character.statusEffects.push_back({ 223140, 45, 84, 1500, 1, 3 });
    character.scenarioQuests.push_back({ 2, 110001, "{}", 0, 0 });
    session.character = std::move(character);
    return session;
}

bahamut::map::ZoneRegistry MakeZoneRegistry()
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = 23001;
    zone.zoneName  = "sea0Field01";
    zone.regionId  = 101;
    zone.classPath = "/Area/Zone/ZoneMasterSeaS0";

    bahamut::map::ZoneRegistry registry;
    (void)registry.AddZone(std::move(zone));
    return registry;
}

std::optional<PreChangeItemInfo> FindServerItemInfo(
    std::initializer_list<const bahamut::map::CharacterCore*> characters,
    std::uint64_t                                             serverItemId)
{
    for (const bahamut::map::CharacterCore* character : characters)
    {
        if (character == nullptr)
        {
            continue;
        }

        for (const bahamut::map::CharacterItemPackage& itemPackage : character->itemPackages)
        {
            for (std::size_t slot = 0; slot < itemPackage.items.size(); ++slot)
            {
                if (itemPackage.items[slot].serverItemId == serverItemId)
                {
                    return PreChangeItemInfo{
                        character->id,
                        itemPackage.packageId,
                        static_cast<std::uint16_t>(slot),
                        itemPackage.items[slot]
                    };
                }
            }
        }
    }

    return std::nullopt;
}

std::vector<RecordedInventoryOperation> RecordedInventoryOperations(
    const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface,
    std::initializer_list<const bahamut::map::CharacterCore*>  preMutationCharacters)
{
    std::vector<RecordedInventoryOperation> operations;

    for (const auto& call : dbInterface.calls())
    {
        if (call.query == std::string(bahamut::map::kInsertServerItemSql))
        {
            RecordedInventoryOperation operation;
            operation.kind              = bahamut::map::ItemChangeKind::AddItem;
            operation.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(0));
            operation.item.itemId       = ParamAs<std::uint32_t>(call.params.at(1));
            operation.item.quantity     = ParamAs<std::uint32_t>(call.params.at(2));
            operation.item.quality      = ParamAs<std::uint8_t>(call.params.at(3));
            operations.push_back(operation);
        }
        else if (call.query == std::string(bahamut::map::kInsertCharacterInventoryItemSql) &&
                 !operations.empty() &&
                 operations.back().kind == bahamut::map::ItemChangeKind::AddItem &&
                 operations.back().characterId == 0)
        {
            operations.back().characterId = ParamAs<std::uint32_t>(call.params.at(0));
            operations.back().packageId   = ParamAs<std::uint16_t>(call.params.at(1));
            operations.back().slot        = ParamAs<std::uint16_t>(call.params.at(3));
        }
        else if (call.query == std::string(bahamut::map::kDeleteCharacterInventoryItemSql))
        {
            RecordedInventoryOperation operation;
            operation.kind              = bahamut::map::ItemChangeKind::RemoveItem;
            operation.characterId       = ParamAs<std::uint32_t>(call.params.at(0));
            operation.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(1));
            operations.push_back(operation);
        }
        else if (call.query == std::string(bahamut::map::kUpdateServerItemQuantitySql))
        {
            RecordedInventoryOperation operation;
            operation.kind              = bahamut::map::ItemChangeKind::UpdateItemQuantity;
            operation.item.quantity     = ParamAs<std::uint32_t>(call.params.at(0));
            operation.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(1));
            operations.push_back(operation);
        }
        else if (call.query == std::string(bahamut::map::kUpdateCharacterInventorySlotSql))
        {
            RecordedInventoryOperation operation;
            operation.kind              = bahamut::map::ItemChangeKind::UpdateItemSlot;
            operation.slot              = ParamAs<std::uint16_t>(call.params.at(0));
            operation.item.serverItemId = ParamAs<std::uint64_t>(call.params.at(1));
            operations.push_back(operation);
        }
    }

    for (RecordedInventoryOperation& operation : operations)
    {
        if (operation.kind == bahamut::map::ItemChangeKind::AddItem)
        {
            continue;
        }

        std::optional<PreChangeItemInfo> info =
            FindServerItemInfo(preMutationCharacters, operation.item.serverItemId);
        if (!info.has_value())
        {
            continue;
        }

        operation.characterId = info->characterId;
        operation.packageId   = info->packageId;
        if (operation.kind != bahamut::map::ItemChangeKind::UpdateItemSlot)
        {
            operation.item.itemId = info->item.itemId;
        }
        if (operation.kind == bahamut::map::ItemChangeKind::RemoveItem)
        {
            operation.slot          = info->slot;
            operation.item.quantity = info->item.quantity;
            operation.item.quality  = info->item.quality;
        }
        else if (operation.kind == bahamut::map::ItemChangeKind::UpdateItemSlot)
        {
            operation.item.itemId   = info->item.itemId;
            operation.item.quantity = info->item.quantity;
        }
    }

    return operations;
}

bahamut::map::CharacterInventoryItem MakeInventoryItem(
    std::uint64_t serverItemId,
    std::uint32_t itemId,
    std::uint32_t quantity,
    std::uint8_t  quality)
{
    bahamut::map::CharacterInventoryItem item;
    item.serverItemId = serverItemId;
    item.itemId       = itemId;
    item.quantity     = quantity;
    item.quality      = quality;
    return item;
}

bahamut::map::MapSession MakeShopSalesmanSession(
    std::uint32_t gilQuantity,
    bool          includeSellItem)
{
    bahamut::map::MapSession session = MakeSession();
    session.character->itemPackages.clear();

    bahamut::map::CharacterItemPackage normalPackage;
    normalPackage.packageId = bahamut::map::kCharacterItemPackageNormal;
    if (includeSellItem)
    {
        normalPackage.items.push_back(MakeInventoryItem(0x500000, 8040001, 2));
    }
    session.character->itemPackages.push_back(std::move(normalPackage));

    bahamut::map::CharacterItemPackage currencyPackage;
    currencyPackage.packageId = bahamut::map::kCharacterItemPackageCurrencyCrystals;
    if (gilQuantity > 0)
    {
        currencyPackage.items.push_back(MakeInventoryItem(0x600000, 1000001, gilQuantity));
    }
    session.character->itemPackages.push_back(std::move(currencyPackage));

    return session;
}

bahamut::map::MapLuaStaticActorEntry MakeShopSalesmanActor(std::uint32_t actorId)
{
    return bahamut::map::MapLuaStaticActorEntry{
        actorId,
        "shop_salesman",
        1000458,
        "chara/npc/populace/shop/PopulaceShopSalesman",
        "PopulaceShopSalesman"
    };
}

bahamut::map::MapLuaRuntimeActionArgument LuaRuntimeNumber(double value)
{
    bahamut::map::MapLuaRuntimeActionArgument argument;
    argument.type        = bahamut::map::MapLuaRuntimeActionArgumentType::Number;
    argument.numberValue = value;
    return argument;
}

bahamut::map::MapTradeTransactionState MakeTradeTransaction()
{
    bahamut::map::MapTradeTransactionState trade;
    trade.relationGroupId    = 0x8000000000000042ULL;
    trade.hostActorId        = 0x100;
    trade.otherActorId       = 0x200;
    trade.otherTraderActorId = 0x200;
    return trade;
}

} // namespace bahamut::test::map_lua_runtime
