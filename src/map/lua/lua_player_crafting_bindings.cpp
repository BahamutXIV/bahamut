#include "lua_player_crafting_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "crafting/crafting_facility.h"
#include "crafting/recipe_support.h"
#include "crafting/synthesis_formulas.h"
#include "lua_binding_arguments.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

namespace
{

[[nodiscard]] std::optional<std::vector<MapLuaCraftInventoryOperation>> parseCraftInventoryOperations(
    const LuaHandleValue& value)
{
    const LuaHandleTable* batch = value.AsTable();
    if (batch == nullptr || !batch->fields.empty() || batch->indexedFields.empty() ||
        batch->indexedFields.size() > 32)
    {
        return std::nullopt;
    }

    std::vector<MapLuaCraftInventoryOperation> operations;
    operations.reserve(batch->indexedFields.size());
    std::int64_t expectedIndex = 1;
    for (const auto& [index, entryValue] : batch->indexedFields)
    {
        if (index != expectedIndex++)
        {
            return std::nullopt;
        }
        const LuaHandleTable* entry = entryValue.AsTable();
        if (entry == nullptr || !entry->indexedFields.empty())
        {
            return std::nullopt;
        }
        const LuaHandleValue*              kindValue     = FindHandleTableField(*entry, "kind");
        const LuaHandleValue*              packageValue  = FindHandleTableField(*entry, "packageId");
        const LuaHandleValue*              itemValue     = FindHandleTableField(*entry, "itemId");
        const LuaHandleValue*              quantityValue = FindHandleTableField(*entry, "quantity");
        const std::optional<std::string>   kind          = kindValue != nullptr ? AsHandleString(*kindValue) : std::nullopt;
        const std::optional<std::uint16_t> packageId =
            packageValue != nullptr ? AsHandleUnsigned<std::uint16_t>(*packageValue) : std::nullopt;
        const std::optional<std::uint32_t> itemId =
            itemValue != nullptr ? AsHandleUnsigned<std::uint32_t>(*itemValue) : std::nullopt;
        const std::optional<std::uint32_t> quantity =
            quantityValue != nullptr ? AsHandleUnsigned<std::uint32_t>(*quantityValue) : std::nullopt;
        if (!kind.has_value() || !packageId.has_value() || !itemId.has_value() || *itemId == 0 ||
            !quantity.has_value() || *quantity == 0)
        {
            return std::nullopt;
        }

        MapLuaCraftInventoryOperation operation;
        operation.packageId                = *packageId;
        operation.itemId                   = *itemId;
        operation.quantity                 = *quantity;
        const LuaHandleValue* qualityValue = FindHandleTableField(*entry, "quality");
        if (qualityValue != nullptr)
        {
            const std::optional<std::uint16_t> quality = AsHandleUnsigned<std::uint16_t>(*qualityValue);
            if (!quality.has_value() || (*quality == 0 && *kind != "removeItemAtSlot"))
            {
                return std::nullopt;
            }
            operation.quality    = *quality;
            operation.hasQuality = true;
        }

        if (*kind == "removeItem")
        {
            operation.kind = MapLuaCraftInventoryOperationKind::RemoveItem;
            for (const auto& [field, ignored] : entry->fields)
            {
                static_cast<void>(ignored);
                if (field != "kind" && field != "packageId" && field != "itemId" &&
                    field != "quantity" && field != "quality")
                {
                    return std::nullopt;
                }
            }
        }
        else if (*kind == "removeItemAtSlot")
        {
            operation.kind                                   = MapLuaCraftInventoryOperationKind::RemoveItemAtSlot;
            const LuaHandleValue*              slotValue     = FindHandleTableField(*entry, "slot");
            const LuaHandleValue*              identityValue = FindHandleTableField(*entry, "serverItemId");
            const std::optional<std::uint16_t> slot =
                slotValue != nullptr ? AsHandleUnsigned<std::uint16_t>(*slotValue) : std::nullopt;
            const std::optional<std::uint64_t> identity =
                identityValue != nullptr ? ExactServerItemId(*identityValue) : std::nullopt;
            if (!slot.has_value() || !identity.has_value())
            {
                return std::nullopt;
            }
            operation.slot         = *slot;
            operation.serverItemId = *identity;
            for (const auto& [field, ignored] : entry->fields)
            {
                static_cast<void>(ignored);
                if (field != "kind" && field != "packageId" && field != "itemId" &&
                    field != "quantity" && field != "quality" && field != "slot" &&
                    field != "serverItemId")
                {
                    return std::nullopt;
                }
            }
        }
        else if (*kind == "addItem")
        {
            operation.kind = MapLuaCraftInventoryOperationKind::AddItem;
            for (const auto& [field, ignored] : entry->fields)
            {
                static_cast<void>(ignored);
                if (field != "kind" && field != "packageId" && field != "itemId" &&
                    field != "quantity" && field != "quality" && field != "sourceItem")
                {
                    return std::nullopt;
                }
            }
            if (const LuaHandleValue* sourceValue = FindHandleTableField(*entry, "sourceItem");
                sourceValue != nullptr)
            {
                const LuaHandleTable* source = sourceValue->AsTable();
                if (source == nullptr || !source->indexedFields.empty())
                {
                    return std::nullopt;
                }
                const LuaHandleValue* sourcePackageValue =
                    FindHandleTableField(*source, "packageId");
                const LuaHandleValue* sourceItemValue =
                    FindHandleTableField(*source, "itemId");
                const LuaHandleValue* sourceSlotValue =
                    FindHandleTableField(*source, "slot");
                const LuaHandleValue* sourceIdentityValue =
                    FindHandleTableField(*source, "serverItemId");
                const std::optional<std::uint16_t> sourcePackage  = sourcePackageValue != nullptr
                                                                        ? AsHandleUnsigned<std::uint16_t>(*sourcePackageValue)
                                                                        : std::nullopt;
                const std::optional<std::uint32_t> sourceItem     = sourceItemValue != nullptr
                                                                        ? AsHandleUnsigned<std::uint32_t>(*sourceItemValue)
                                                                        : std::nullopt;
                const std::optional<std::uint16_t> sourceSlot     = sourceSlotValue != nullptr
                                                                        ? AsHandleUnsigned<std::uint16_t>(*sourceSlotValue)
                                                                        : std::nullopt;
                const std::optional<std::uint64_t> sourceIdentity = sourceIdentityValue != nullptr
                                                                        ? ExactServerItemId(*sourceIdentityValue)
                                                                        : std::nullopt;
                if (!sourcePackage.has_value() || !sourceItem.has_value() || *sourceItem == 0 ||
                    !sourceSlot.has_value() || !sourceIdentity.has_value())
                {
                    return std::nullopt;
                }
                for (const auto& [field, ignored] : source->fields)
                {
                    static_cast<void>(ignored);
                    if (field != "packageId" && field != "itemId" && field != "slot" &&
                        field != "serverItemId")
                    {
                        return std::nullopt;
                    }
                }
                operation.sourceItem = MapLuaCraftInventorySourceItem{
                    *sourcePackage, *sourceItem, *sourceSlot, *sourceIdentity
                };
            }
        }
        else
        {
            return std::nullopt;
        }
        operations.push_back(operation);
    }
    return operations;
}

} // namespace

ResultsArmResult CallResultsScope::CallSynthesisArm() const
{
    if (name == "beginSynthesis" || name == "completeSynthesis" || name == "cancelSynthesis" || name == "beginLocalGuildleveSynthesis" || name == "completeLocalGuildleveSynthesis")
    {
        if (!impl_->EntityExists(key) || !impl_->context.session.character ||
            impl_->context.session.character->id != key.actorId ||
            !impl_->context.synthesisSessionHandler)
        {
            return std::vector<LuaHandleValue>{ false, "unavailable" };
        }
        const bool local  = name == "beginLocalGuildleveSynthesis" || name == "completeLocalGuildleveSynthesis";
        const bool begin  = name == "beginSynthesis" || name == "beginLocalGuildleveSynthesis";
        const bool cancel = name == "cancelSynthesis";
        // A completion may also report its quality EXP bonus percent.
        const bool hasBonus = !begin && !cancel && arguments.size() == (local ? 5U : 4U);
        if (!hasBonus && arguments.size() != (cancel ? 1U : local ? (begin ? 6U : 4U)
                                                                  : 3U))
        {
            return std::vector<LuaHandleValue>{ false, "invalidOperation" };
        }
        MapLuaSynthesisRequest request;
        request.local = local;
        std::vector<MapLuaLocalGuildleveEntry> localDefinitions;
        if (local)
        {
            if (!impl_->context.localGuildlevePublisherDefinitions)
            {
                return std::vector<LuaHandleValue>{ false, "unavailable" };
            }
            localDefinitions = impl_->context.localGuildlevePublisherDefinitions();
            if (localDefinitions.empty())
            {
                return std::vector<LuaHandleValue>{ false, "unavailable" };
            }
            request.localDefinitions = localDefinitions;
            if (begin)
            {
                const auto    id               = AsHandleUnsigned<std::uint32_t>(arguments[3]);
                const auto    variant          = AsHandleUnsigned<std::uint8_t>(arguments[4]);
                const auto    generation       = AsHandleString(arguments[5]);
                std::uint64_t parsedGeneration = 0;
                if (!id || !variant || *variant < 1 || *variant > 4 || !generation || generation->empty() || generation->front() == '0')
                {
                    return std::vector<LuaHandleValue>{ false, "invalidOperation" };
                }
                const auto parsed = std::from_chars(generation->data(), generation->data() + generation->size(), parsedGeneration);
                if (parsed.ec != std::errc{} || parsed.ptr != generation->data() + generation->size() || parsedGeneration == 0)
                {
                    return std::vector<LuaHandleValue>{ false, "invalidOperation" };
                }
                request.localGuildleveId = *id;
                request.localVariant     = *variant;
                request.localGeneration  = parsedGeneration;
            }
            else
            {
                const auto* quality = std::get_if<double>(&arguments[3].value);
                if (!quality || !std::isfinite(*quality) || *quality < 0 || *quality > 1000)
                {
                    return std::vector<LuaHandleValue>{ false, "invalidOperation" };
                }
                request.finalQuality = *quality;
            }
        }
        request.operation = begin ? MapLuaSynthesisOperation::Begin : cancel ? MapLuaSynthesisOperation::Cancel
                                                                             : MapLuaSynthesisOperation::Complete;
        std::optional<std::vector<MapLuaCraftInventoryOperation>> operations;
        std::optional<std::string>                                token;
        if (begin)
        {
            const auto recipeId = AsHandleUnsigned<std::uint32_t>(arguments[0]);
            const auto recipe   = std::find_if(impl_->context.recipes.begin(), impl_->context.recipes.end(), [&](const auto& row)
                                               {
                                                 return recipeId && row.id == *recipeId;
                                               });
            if (recipe == impl_->context.recipes.end())
            {
                return std::vector<LuaHandleValue>{ false, "invalidRecipe" };
            }
            const auto toolSlot = AsHandleUnsigned<std::uint16_t>(arguments[2]);
            if (!toolSlot || *toolSlot > 1)
            {
                return std::vector<LuaHandleValue>{ false, "invalidRecipe" };
            }
            request.toolSlot = *toolSlot;
            request.recipe   = &*recipe;
        }
        else
        {
            token = AsHandleString(arguments[0]);
            if (!token || token->empty())
            {
                return std::vector<LuaHandleValue>{ false, "staleSynthesis" };
            }
            request.token = *token;
            if (!cancel)
            {
                const auto experience = AsHandleUnsigned<std::uint32_t>(arguments[2]);
                if (!experience || *experience > 75000)
                {
                    return std::vector<LuaHandleValue>{ false, "invalidOperation" };
                }
                request.experience = *experience;
                if (hasBonus)
                {
                    const auto bonus = AsHandleUnsigned<std::uint32_t>(arguments[local ? 4U : 3U]);
                    const auto limit = crafting::SynthesisExperience::GetQualityBonusPercent(crafting::kMaxSynthesisQuality);
                    if (!bonus || *bonus > static_cast<std::uint32_t>(limit))
                    {
                        return std::vector<LuaHandleValue>{ false, "invalidOperation" };
                    }
                    request.qualityBonusPercent = *bonus;
                }
            }
        }
        if (!cancel)
        {
            operations = parseCraftInventoryOperations(arguments[1]);
            if (!operations)
            {
                return std::vector<LuaHandleValue>{ false, "invalidOperation" };
            }
            request.operations = *operations;
        }
        const auto result = impl_->context.synthesisSessionHandler(request);
        if (!result.error.empty())
        {
            return std::vector<LuaHandleValue>{ false, result.error };
        }
        if (begin)
        {
            return std::vector<LuaHandleValue>{ result.token, LuaHandleValue() };
        }
        if (local && !cancel)
        {
            // A local craft also answers the EXP it paid, which is 0 when EXP was refused.
            return std::vector<LuaHandleValue>{ true, LuaHandleValue(), static_cast<double>(result.paidExperience) };
        }
        return std::vector<LuaHandleValue>{ true, LuaHandleValue() };
    }

    return {};
}

std::optional<std::vector<LuaHandleValue>> CallResultsScope::CallApplyInventoryOperations() const
{
    if (!impl_->EntityExists(key) || !impl_->context.session.character.has_value() ||
        impl_->context.session.character->id != key.actorId || arguments.size() != 1)
    {
        return std::nullopt;
    }

    const std::optional<std::vector<MapLuaCraftInventoryOperation>> operations =
        parseCraftInventoryOperations(arguments.front());
    if (!operations.has_value())
    {
        return std::vector<LuaHandleValue>{ false, "invalidOperation" };
    }
    if (!impl_->context.applyCraftInventoryBatch)
    {
        return std::vector<LuaHandleValue>{ false, "unavailable" };
    }
    const std::string error = impl_->context.applyCraftInventoryBatch(*operations);
    return error.empty()
               ? std::vector<LuaHandleValue>{ true, LuaHandleValue() }
               : std::vector<LuaHandleValue>{ false, error };
}

ArmResult CallEntityScope::CallCraftingArms() const
{
    const ClassId activeCraftClass = character->parameters.mainSkill;
    const int     activeCraftLevel = character->classLevels
                                         .GetLevelForClassId(activeCraftClass)
                                         .value_or(character->parameters.mainSkillLevel);
    if (name == "getCraftsmanship")
    {
        return static_cast<double>(character->parameters.craftsmanship);
    }
    if (name == "getMagicCraftsmanship")
    {
        return static_cast<double>(character->parameters.magicCraftsmanship);
    }
    if (name == "getCraftControl")
    {
        return static_cast<double>(character->parameters.control);
    }
    if (name == "getCraftingQualityAttribute")
    {
        const std::optional<int> handArg = arguments.size() <= 0
                                               ? std::optional<int>(1)
                                               : HandleSignedOr<int>(arguments[0], 1);
        if (!handArg.has_value())
        {
            return std::nullopt;
        }
        const int                       hand      = *handArg;
        crafting::CraftQualityAttribute attribute = crafting::CraftQualityAttribute::None;
        try
        {
            attribute = crafting::GetCraftQualityAttribute(activeCraftClass, hand);
        }
        catch (...)
        {
            return 0.0;
        }
        switch (attribute)
        {
            case crafting::CraftQualityAttribute::Vitality:
                return static_cast<double>(character->parameters.vitality);
            case crafting::CraftQualityAttribute::Strength:
                return static_cast<double>(character->parameters.strength);
            case crafting::CraftQualityAttribute::Dexterity:
                return static_cast<double>(character->parameters.dexterity);
            case crafting::CraftQualityAttribute::Intelligence:
                return static_cast<double>(character->parameters.intelligence);
            case crafting::CraftQualityAttribute::Mind:
                return static_cast<double>(character->parameters.mind);
            case crafting::CraftQualityAttribute::Piety:
                return static_cast<double>(character->parameters.piety);
            case crafting::CraftQualityAttribute::None:
                return 0.0;
        }
    }
    if (name == "getHqGearCraftChanceBonus" || name == "getDoubleDownCraftChanceBonus")
    {
        return 0.0;
    }
    if (name == "getCraftingSynthesisExperience")
    {
        const std::optional<int> recipeRankArg = arguments.size() <= 0
                                                     ? std::optional<int>(activeCraftLevel)
                                                     : HandleSignedOr<int>(arguments[0], activeCraftLevel);
        if (!recipeRankArg.has_value())
        {
            return std::nullopt;
        }
        const int                recipeRank       = *recipeRankArg;
        const std::optional<int> qualityGainedArg = arguments.size() <= 1
                                                        ? std::optional<int>(0)
                                                        : HandleSignedOr<int>(arguments[1], 0);
        if (!qualityGainedArg.has_value())
        {
            return std::nullopt;
        }
        const int qualityGained = *qualityGainedArg;
        return static_cast<double>(crafting::SynthesisExperience::GetExperience(
            activeCraftLevel, recipeRank, qualityGained));
    }
    if (name == "getCraftingQualityExperienceBonusPercent")
    {
        const std::optional<int> qualityGainedArg = arguments.size() <= 0
                                                        ? std::optional<int>(0)
                                                        : HandleSignedOr<int>(arguments[0], 0);
        if (!qualityGainedArg.has_value())
        {
            return std::nullopt;
        }
        const int qualityGained = *qualityGainedArg;
        return static_cast<double>(
            crafting::SynthesisExperience::GetQualityBonusPercent(qualityGained));
    }
    if (name == "getCraftingSynthesisAbilityTable")
    {
        std::map<std::int64_t, LuaHandleValue> indexed;
        std::int64_t                           index = 1;
        if (activeCraftClass >= ClassId::Crp && activeCraftClass <= ClassId::Cul &&
            character->hotbar.classId == activeCraftClass)
        {
            for (const CharacterHotbarEntry& entry : character->hotbar.entries)
            {
                const auto& definitions = impl_->context.synthesisActions;
                if (std::any_of(definitions.begin(), definitions.end(), [&entry](const SynthesisAction& action)
                                {
                                    return action.id == entry.commandId;
                                }))
                {
                    indexed.emplace(index++, static_cast<double>(entry.commandId));
                    if (index > 5)
                    {
                        break;
                    }
                }
            }
        }
        return LuaHandleValue::Table({}, std::move(indexed));
    }
    if (name == "getCraftingFacilityId")
    {
        constexpr std::uint32_t facilityStatusId = static_cast<std::uint32_t>(bahamut::StatusEffect::SynthesisSupport);
        std::uint64_t           tier             = 0;
        std::uint64_t           supportedClass   = 0;
        if (const StatusEffect* effect = session.statusEffects.Get(ToEffectId(facilityStatusId)))
        {
            tier           = effect->tier;
            supportedClass = effect->magnitude;
        }
        else
        {
            const auto found = std::find_if(
                character->statusEffects.begin(), character->statusEffects.end(), [facilityStatusId](const CharacterStatusEffect& effect)
                {
                    return effect.statusId == facilityStatusId;
                });
            if (found != character->statusEffects.end())
            {
                tier           = found->tier;
                supportedClass = found->magnitude;
            }
        }
        if (tier == 0 || tier > 3 || supportedClass > std::numeric_limits<int>::max())
        {
            return 0.0;
        }
        return static_cast<double>(crafting::CraftingFacilityId(
            activeCraftClass, static_cast<int>(tier), static_cast<int>(supportedClass)));
    }
    if (name == "purchaseCraftingFacility")
    {
        const std::optional<std::uint32_t> npcClass =
            arguments.empty() ? std::nullopt : AsHandleUnsigned<std::uint32_t>(arguments[0]);
        const std::optional<std::uint32_t> tier =
            arguments.size() < 2 ? std::nullopt : AsHandleUnsigned<std::uint32_t>(arguments[1]);
        if (!npcClass.has_value() || !tier.has_value() || *tier > 3)
        {
            return false;
        }
        const auto  provider           = ResolveEntity({ session.currentEventOwner });
        const auto* providerFields     = provider.has_value() ? provider->AsTable() : nullptr;
        const auto* providerClassField = providerFields == nullptr ? nullptr
                                                                   : FindHandleValueField(*provider, "actorClassId");
        if (providerClassField == nullptr || AsHandleUnsigned<std::uint32_t>(*providerClassField) != npcClass)
        {
            return false;
        }
        const int price         = crafting::CraftingFacilityPrice(*npcClass, static_cast<int>(*tier));
        const int providerClass = crafting::CraftingFacilityProviderClass(*npcClass);
        if (price < 0 || providerClass < 0)
        {
            return false;
        }

        std::vector<CharacterInventoryItem>& currency =
            impl_->ProjectedPackage(kCharacterItemPackageCurrencyCrystals);
        std::uint64_t gil = 0;
        for (const CharacterInventoryItem& item : currency)
        {
            if (item.itemId == kGilItemId && item.quality == 1)
            {
                gil += item.quantity;
            }
        }
        if (gil < static_cast<std::uint64_t>(price))
        {
            return false;
        }

        std::uint32_t remaining = static_cast<std::uint32_t>(price);
        for (std::size_t index = currency.size(); index > 0 && remaining > 0; --index)
        {
            CharacterInventoryItem& item = currency[index - 1];
            if (item.itemId != kGilItemId || item.quality != 1 || item.quantity == 0)
            {
                continue;
            }
            const std::uint32_t removed = std::min(remaining, item.quantity);
            item.quantity -= removed;
            remaining -= removed;
            if (item.quantity == 0)
            {
                currency.erase(currency.begin() + (index - 1));
            }
        }

        const std::vector<LuaHandleValue> statusArguments = {
            static_cast<double>(static_cast<std::uint32_t>(bahamut::StatusEffect::SynthesisSupport)),
            static_cast<double>(*tier),
            static_cast<double>(providerClass),
            static_cast<double>(crafting::kCraftingFacilityDurationSec),
            0.0,
        };
        const std::uint64_t sequence = impl_->NextSequence();
        if (!impl_->RememberStatusAdded(
                key.actorId,
                static_cast<std::uint32_t>(bahamut::StatusEffect::SynthesisSupport),
                statusArguments,
                sequence))
        {
            return std::nullopt;
        }
        const std::vector<LuaHandleValue> purchaseArguments = {
            static_cast<double>(*npcClass), static_cast<double>(*tier)
        };
        impl_->Record(LuaHandleKey::Entity(key), "purchaseCraftingFacility", purchaseArguments, sequence);
        return true;
    }
    if (name == "getRecentRecipes" || name == "getAwardedRecipes")
    {
        std::map<std::int64_t, LuaHandleValue> indexed;
        std::int64_t                           index = 1;
        if (impl_->context.readRecipeHistory)
        {
            const bool awarded = name == "getAwardedRecipes";
            for (std::uint32_t recipeId :
                 impl_->context.readRecipeHistory(character->id, awarded))
            {
                indexed.emplace(index++, static_cast<double>(recipeId));
            }
        }
        return LuaHandleValue::Table({}, std::move(indexed));
    }
    if (name == "addRecentRecipe" || name == "addAwardedRecipe")
    {
        const std::optional<std::uint32_t> recipeId = arguments.empty()
                                                          ? std::nullopt
                                                          : AsHandleUnsigned<std::uint32_t>(arguments[0]);
        if (recipeId.has_value() && impl_->context.addRecipeHistory)
        {
            impl_->context.addRecipeHistory(
                character->id, *recipeId, name == "addAwardedRecipe");
        }
        return LuaHandleValue();
    }
    if (name == "getCraftingRecipeRank" || name == "isDyeRecipe" ||
        name == "getDyeIngredients" || name == "getCraftingResultItemId")
    {
        const std::optional<std::uint32_t> recipeId = arguments.empty()
                                                          ? std::nullopt
                                                          : AsHandleUnsigned<std::uint32_t>(arguments[0]);
        const auto                         recipe   = recipeId.has_value()
                                                          ? std::find_if(
                                                                impl_->context.recipes.begin(),
                                                                impl_->context.recipes.end(),
                                                                [recipeId](const MapLuaRecipeEntry& entry)
                                                                {
                                          return entry.id == *recipeId;
                                                                })
                                                          : impl_->context.recipes.end();
        if (recipe == impl_->context.recipes.end())
        {
            return name == "isDyeRecipe" ? std::optional<LuaHandleValue>(false)
                                         : std::optional<LuaHandleValue>(LuaHandleValue());
        }
        if (name == "getCraftingRecipeRank")
        {
            return static_cast<double>(recipe->level);
        }
        const crafting::DyeIngredients dye = crafting::GetDyeIngredients(
            recipe->resultItemId,
            recipe->resultQuantity,
            recipe->crystalId1,
            recipe->crystalQuantity1,
            recipe->crystalId2,
            recipe->crystalQuantity2,
            recipe->materials);
        if (name == "isDyeRecipe")
        {
            return dye.isDyeRecipe;
        }
        if (name == "getDyeIngredients")
        {
            if (!dye.isDyeRecipe)
            {
                return LuaHandleValue();
            }
            return LuaHandleValue::Table({
                { "equipmentItemId", static_cast<double>(dye.equipmentItemId) },
                { "dyeItemId", static_cast<double>(dye.dyeItemId) },
            });
        }
        const std::optional<std::uint8_t> assessedArg = arguments.size() <= 1
                                                            ? std::optional<std::uint8_t>(2)
                                                            : HandleUnsignedOr<std::uint8_t>(arguments[1], 2);
        if (!assessedArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint8_t  assessed = *assessedArg;
        const std::uint32_t result   = assessed > 1
                                           ? crafting::HqResultItemId(recipe->resultItemId)
                                           : recipe->resultItemId;
        return static_cast<double>(result);
    }
    if (name == "setCraftingOrb" || name == "playCraftingStepResult" ||
        name == "playCraftingCompletion")
    {
        std::vector<LuaHandleValue> recorded;
        if (name == "setCraftingOrb")
        {
            const std::optional<int> glowArg = arguments.size() <= 0
                                                   ? std::optional<int>(0)
                                                   : HandleSignedOr<int>(arguments[0], 0);
            if (!glowArg.has_value())
            {
                return std::nullopt;
            }
            const int                glow       = *glowArg;
            const std::optional<int> elementArg = arguments.size() <= 1
                                                      ? std::optional<int>(0)
                                                      : HandleSignedOr<int>(arguments[1], 0);
            if (!elementArg.has_value())
            {
                return std::nullopt;
            }
            const int element = *elementArg;
            if (glow < 0 || glow > 3 || element < 0 || element > 6)
            {
                return false;
            }
            recorded = { static_cast<double>(glow), static_cast<double>(element) };
        }
        else if (name == "playCraftingStepResult")
        {
            const std::optional<std::uint32_t> commandId = arguments.empty()
                                                               ? std::nullopt
                                                               : AsHandleUnsigned<std::uint32_t>(arguments[0]);
            const std::optional<std::uint32_t> outcome   = arguments.size() < 2
                                                               ? std::nullopt
                                                               : AsHandleUnsigned<std::uint32_t>(arguments[1]);
            if (!commandId.has_value() || !outcome.has_value() || *outcome < 1 || *outcome > 4)
            {
                return false;
            }
            recorded = { static_cast<double>(*commandId), static_cast<double>(*outcome) };
        }
        else
        {
            const std::optional<bool> first =
                arguments.empty() ? std::optional<bool>(false) : HandleBooleanOr(arguments[0], false);
            const std::optional<bool> second =
                arguments.size() < 2 ? std::optional<bool>(false) : HandleBooleanOr(arguments[1], false);
            if (!first.has_value() || !second.has_value())
            {
                return std::nullopt;
            }
            recorded = { *first, *second };
        }
        impl_->Record(LuaHandleKey::Entity(key), name, recorded);
        return true;
    }

    return {};
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeCraftingOrbAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> glow =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    const std::optional<std::uint32_t> element =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!glow.has_value() || !element.has_value() || *glow > 3 || *element > 6)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind     = MapLuaRuntimeActionKind::CraftingOrb;
    action.itemId   = crafting::CraftingPresentation::GetOrbState(*glow, *element);
    action.quantity = *element;
    action.quality  = static_cast<std::uint16_t>(*glow);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeCraftingStepResultAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const std::optional<std::uint32_t> commandId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    const std::optional<std::uint32_t> outcome =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!commandId.has_value() || *commandId > std::numeric_limits<std::uint16_t>::max() ||
        !outcome.has_value() || *outcome < 1 || *outcome > 4)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind        = MapLuaRuntimeActionKind::CraftingStepResult;
    action.animationId = *commandId;
    action.itemId      = crafting::CraftingPresentation::GetStepEffect(*outcome);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeCraftingCompletionAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    const bool success     = call.arguments.empty()
                                 ? false
                                 : ReadBooleanArgument(call.arguments, 0).value_or(false);
    const bool highQuality = call.arguments.size() < 2
                                 ? false
                                 : ReadBooleanArgument(call.arguments, 1).value_or(false);

    MapLuaRuntimeAction action;
    action.kind        = MapLuaRuntimeActionKind::CraftingCompletion;
    action.animationId = success ? 0x10065000u : 0x10066000u;
    action.itemId      = crafting::CraftingPresentation::GetCompletionEffect(success, highQuality);
    action.quantity    = success ? 1U : 0U;
    action.quality     = highQuality ? 1U : 0U;
    return action;
}

} // namespace bahamut::map
