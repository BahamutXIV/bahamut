#include "lua_quest_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "actor/character_state.h"
#include "lua/lua_handles.h"
#include "lua/lua_host.h"
#include "lua_binding_arguments.h"
#include "lua_binding_names.h"
#include "lua_command.h"
#include "lua_handle_resolver.h"
#include "lua_runtime.h"
#include "map_lua_static_actor.h"
#include "map_session_container.h"
#include "parameter_data.h"
#include "quest_journal.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace bahamut::map
{

namespace
{

[[nodiscard]] const LuaHandleValue* findTableIndex(
    const LuaHandleValue& tableValue,
    std::int64_t          index)
{
    const LuaHandleTable* table = AsHandleTable(tableValue);
    if (table == nullptr)
    {
        return nullptr;
    }
    const auto found = table->indexedFields.find(index);
    return found == table->indexedFields.end() ? nullptr : &found->second;
}

[[nodiscard]] std::string questActorName(
    std::span<const MapLuaStaticActorEntry> actors,
    const CharacterScenarioQuest&           quest)
{
    const std::uint32_t           actorId = quest.PackedQuestId();
    const MapLuaStaticActorEntry* actor   = FindStaticActorEntry(actors, actorId);
    return actor == nullptr ? std::string() : actor->actorName;
}

[[nodiscard]] bool isQuestConsumedItemList(const LuaHandleValue& value)
{
    const LuaHandleTable* list = value.AsTable();
    if (list == nullptr || !list->fields.empty() || list->indexedFields.empty() || list->indexedFields.size() > 4)
    {
        return false;
    }
    std::int64_t expectedIndex = 1;
    for (const auto& [index, entryValue] : list->indexedFields)
    {
        const LuaHandleTable* entry = entryValue.AsTable();
        if (index != expectedIndex++ || entry == nullptr || !entry->indexedFields.empty() || entry->fields.size() != 3)
        {
            return false;
        }
        const LuaHandleValue* itemId    = FindHandleTableField(*entry, "itemId");
        const LuaHandleValue* quantity  = FindHandleTableField(*entry, "quantity");
        const LuaHandleValue* packageId = FindHandleTableField(*entry, "package");
        if (itemId == nullptr || AsHandleUnsigned<std::uint32_t>(*itemId).value_or(0) == 0 || quantity == nullptr ||
            AsHandleUnsigned<std::uint32_t>(*quantity).value_or(0) == 0 || packageId == nullptr ||
            !AsHandleUnsigned<std::uint16_t>(*packageId).has_value())
        {
            return false;
        }
    }
    return true;
}

// Native quest rewards grant normal-quality items only.
[[nodiscard]] bool isQuestRewardItemList(const LuaHandleValue& value)
{
    const LuaHandleTable* list = value.AsTable();
    if (list == nullptr || !list->fields.empty() || list->indexedFields.empty() || list->indexedFields.size() > 4)
    {
        return false;
    }
    std::int64_t expectedIndex = 1;
    for (const auto& [index, entryValue] : list->indexedFields)
    {
        const LuaHandleTable* entry = entryValue.AsTable();
        if (index != expectedIndex++ || entry == nullptr || !entry->indexedFields.empty())
        {
            return false;
        }
        const LuaHandleValue* itemId = FindHandleTableField(*entry, "itemId");
        if (itemId == nullptr || AsHandleUnsigned<std::uint32_t>(*itemId).value_or(0) == 0)
        {
            return false;
        }
        for (const auto& [name, field] : entry->fields)
        {
            if ((name == "quantity" && AsHandleUnsigned<std::uint32_t>(field).value_or(0) == 0) ||
                (name == "quality" && AsHandleUnsigned<std::uint16_t>(field).value_or(0) != 1) ||
                (name != "itemId" && name != "quantity" && name != "quality"))
            {
                return false;
            }
        }
    }
    return true;
}

// rewards.consume is a list of one to four { itemId, quantity, package } rows.
[[nodiscard]] std::optional<std::vector<MapLuaQuestConsumedItem>> readQuestConsumedItems(
    const lua::LuaCallbackTableField& consume)
{
    if (consume.type != lua::LuaCallbackArgumentType::Table || !consume.tableFunctions.empty() ||
        consume.tableFields.empty() || consume.tableFields.size() > 4)
    {
        return std::nullopt;
    }
    const lua::LuaCallbackArgument list{
        .type        = lua::LuaCallbackArgumentType::Table,
        .tableFields = consume.tableFields
    };
    std::vector<MapLuaQuestConsumedItem> items;
    for (std::int32_t index = 1; index <= static_cast<std::int32_t>(consume.tableFields.size()); ++index)
    {
        const lua::LuaCallbackTableField* entry = FindTableIndex(list, index);
        if (entry == nullptr || entry->type != lua::LuaCallbackArgumentType::Table || !entry->tableFunctions.empty() ||
            entry->tableFields.size() != 3)
        {
            return std::nullopt;
        }
        const lua::LuaCallbackArgument row{
            .type        = lua::LuaCallbackArgumentType::Table,
            .tableFields = entry->tableFields
        };
        const std::optional<std::uint32_t> itemId    = ReadUnsignedIntegerField<std::uint32_t>(FindTableField(row, "itemId"));
        const std::optional<std::uint32_t> quantity  = ReadUnsignedIntegerField<std::uint32_t>(FindTableField(row, "quantity"));
        const std::optional<std::uint16_t> packageId = ReadUnsignedIntegerField<std::uint16_t>(FindTableField(row, "package"));
        if (!itemId.has_value() || *itemId == 0 || !quantity.has_value() || *quantity == 0 || !packageId.has_value())
        {
            return std::nullopt;
        }
        items.push_back({ *itemId, *quantity, *packageId });
    }
    return items;
}

} // namespace

[[nodiscard]] std::string FindStaticActorName(
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    std::uint32_t                              actorId)
{
    for (const MapLuaStaticActorEntry& actor : staticActors)
    {
        if (actor.actorId == actorId)
        {
            return actor.actorName;
        }
    }

    return {};
}

[[nodiscard]] bool IsQuestStaticActorId(
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    std::uint32_t                              actorId)
{
    for (const MapLuaStaticActorEntry& actor : staticActors)
    {
        if (actor.actorId == actorId)
        {
            return actor.isQuest || actor.classPath.rfind("/Quest/", 0) == 0;
        }
    }

    return false;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeSetQuestGraphicAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> playerActorId =
        ReadActorIdArgument(call.arguments, 1);
    std::optional<std::int32_t> questGraphic =
        ReadSignedNumberArgument<std::int32_t>(call.arguments, 2);
    if (!actorId.has_value() || !playerActorId.has_value() || !questGraphic.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind         = MapLuaRuntimeActionKind::SetActorQuestGraphic;
    action.actorId      = *actorId;
    action.questGraphic = *questGraphic;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestTransitionAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    const std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value() || call.arguments.size() < 2 ||
        call.arguments[1].type != lua::LuaCallbackArgumentType::Table)
    {
        return std::nullopt;
    }

    const lua::LuaCallbackArgument&   specification  = call.arguments[1];
    const lua::LuaCallbackTableField* milestoneField = FindTableField(specification, "milestone");
    const lua::LuaCallbackTableField* causeField     = FindTableField(specification, "cause");
    const lua::LuaCallbackTableField* progField      = FindTableField(specification, "prog");
    if (milestoneField == nullptr || milestoneField->type != lua::LuaCallbackArgumentType::String ||
        causeField == nullptr || causeField->type != lua::LuaCallbackArgumentType::String ||
        progField == nullptr || progField->type != lua::LuaCallbackArgumentType::Table)
    {
        return std::nullopt;
    }

    const std::optional<std::int32_t> progFrom = ReadSignedIntegerField<std::int32_t>(
        FindTableField(lua::LuaCallbackArgument{
                           .type           = lua::LuaCallbackArgumentType::Table,
                           .tableFields    = progField->tableFields,
                           .tableFunctions = progField->tableFunctions },
                       "from"));
    const std::optional<std::int32_t> progTo = ReadSignedIntegerField<std::int32_t>(
        FindTableField(lua::LuaCallbackArgument{
                           .type           = lua::LuaCallbackArgumentType::Table,
                           .tableFields    = progField->tableFields,
                           .tableFunctions = progField->tableFunctions },
                       "to"));
    if (!progFrom.has_value() || !progTo.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::QuestTransition;
    action.actorId             = *actorId;
    action.questActorName      = FindStaticActorName(staticActors, *actorId);
    action.transitionMilestone = milestoneField->stringValue;
    action.transitionCause     = causeField->stringValue;
    action.transitionProgFrom  = *progFrom;
    action.transitionProgTo    = *progTo;
    action.transitionHasProg   = true;

    if (action.transitionCause != "immediate" && action.transitionCause != "eventFinish" &&
        action.transitionCause != "coroutineComplete")
    {
        return std::nullopt;
    }

    const lua::LuaCallbackArgument journal = [&]()
    {
        const lua::LuaCallbackTableField* field = FindTableField(specification, "journal");
        if (field == nullptr)
        {
            return lua::LuaCallbackArgument{};
        }
        if (field->type != lua::LuaCallbackArgumentType::Table || !field->tableFunctions.empty())
        {
            return lua::LuaCallbackArgument{
                .type = lua::LuaCallbackArgumentType::Nil
            };
        }
        return lua::LuaCallbackArgument{
            .type           = lua::LuaCallbackArgumentType::Table,
            .tableFields    = field->tableFields,
            .tableFunctions = field->tableFunctions
        };
    }();
    if (FindTableField(specification, "journal") != nullptr &&
        journal.type != lua::LuaCallbackArgumentType::Table)
    {
        return std::nullopt;
    }
    if (journal.type == lua::LuaCallbackArgumentType::Table)
    {
        if (const auto* phase = FindTableField(journal, "phase"); phase != nullptr)
        {
            const std::optional<std::uint32_t> value = ReadUnsignedIntegerField<std::uint32_t>(phase);
            if (!value.has_value())
            {
                return std::nullopt;
            }
            action.transitionJournalPhase    = *value;
            action.transitionHasJournalPhase = true;
        }
        // Script-named flags use CharVars; transition specs reject journal.flags.
        if (FindTableField(journal, "flags") != nullptr)
        {
            return std::nullopt;
        }
        if (const auto* counters = FindTableField(journal, "counters"); counters != nullptr)
        {
            if (counters->type != lua::LuaCallbackArgumentType::Table ||
                !counters->tableFunctions.empty())
            {
                return std::nullopt;
            }
            for (const lua::LuaCallbackTableField& field : counters->tableFields)
            {
                if (field.key == lua::LuaCallbackTableFieldKey::Name ||
                    field.integerKey < 0 || field.integerKey >= 4)
                {
                    return std::nullopt;
                }
            }
            for (std::uint8_t index = 0; index < 4; ++index)
            {
                // Counter keys are explicit zero-based journal indexes.
                lua::LuaCallbackArgument nested{
                    .type           = lua::LuaCallbackArgumentType::Table,
                    .tableFields    = counters->tableFields,
                    .tableFunctions = counters->tableFunctions
                };
                const lua::LuaCallbackTableField* value =
                    FindTableIndex(nested, index);
                if (value == nullptr)
                {
                    continue;
                }
                const std::optional<std::uint16_t> counter =
                    ReadUnsignedIntegerField<std::uint16_t>(value);
                if (!counter.has_value())
                {
                    return std::nullopt;
                }
                action.transitionJournalCounters[index] = *counter;
                action.transitionJournalCounterMask |= static_cast<std::uint8_t>(1U << index);
            }
        }
    }
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestOutcomeAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    const std::optional<std::uint32_t> actorId = ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value() || call.arguments.size() < 2 ||
        call.arguments[1].type != lua::LuaCallbackArgumentType::Table)
    {
        return std::nullopt;
    }

    const lua::LuaCallbackArgument&   specification  = call.arguments[1];
    const lua::LuaCallbackTableField* milestoneField = FindTableField(specification, "milestone");
    const lua::LuaCallbackTableField* causeField     = FindTableField(specification, "cause");
    const lua::LuaCallbackTableField* progField      = FindTableField(specification, "prog");
    if (milestoneField == nullptr || milestoneField->type != lua::LuaCallbackArgumentType::String ||
        causeField == nullptr || causeField->type != lua::LuaCallbackArgumentType::String ||
        progField == nullptr || progField->type != lua::LuaCallbackArgumentType::Table)
    {
        return std::nullopt;
    }
    const std::optional<std::int32_t> progFrom = ReadSignedIntegerField<std::int32_t>(
        FindTableField(lua::LuaCallbackArgument{
                           .type           = lua::LuaCallbackArgumentType::Table,
                           .tableFields    = progField->tableFields,
                           .tableFunctions = progField->tableFunctions },
                       "from"));
    if (!progFrom.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                = MapLuaRuntimeActionKind::QuestOutcome;
    action.actorId             = *actorId;
    action.questActorName      = FindStaticActorName(staticActors, *actorId);
    action.transitionMilestone = milestoneField->stringValue;
    action.transitionCause     = causeField->stringValue;
    action.transitionProgFrom  = *progFrom;
    if (action.transitionCause != "immediate" && action.transitionCause != "eventFinish" &&
        action.transitionCause != "coroutineComplete")
    {
        return std::nullopt;
    }

    const lua::LuaCallbackTableField* rewardsField = FindTableField(specification, "rewards");
    if (rewardsField == nullptr)
    {
        return action;
    }
    if (rewardsField->type != lua::LuaCallbackArgumentType::Table || !rewardsField->tableFunctions.empty())
    {
        return std::nullopt;
    }
    const lua::LuaCallbackArgument rewards{
        .type           = lua::LuaCallbackArgumentType::Table,
        .tableFields    = rewardsField->tableFields,
        .tableFunctions = rewardsField->tableFunctions
    };
    for (const lua::LuaCallbackTableField& field : rewardsField->tableFields)
    {
        if (field.key != lua::LuaCallbackTableFieldKey::Name ||
            (field.name != "exp" && field.name != "gil" && field.name != "seal_company" && field.name != "seal_amount" &&
             field.name != "consume" && field.name != "items"))
        {
            return std::nullopt;
        }
    }
    if (const lua::LuaCallbackTableField* consume = FindTableField(rewards, "consume"); consume != nullptr)
    {
        std::optional<std::vector<MapLuaQuestConsumedItem>> items = readQuestConsumedItems(*consume);
        if (!items.has_value())
        {
            return std::nullopt;
        }
        action.questRewardConsume = std::move(*items);
    }
    if (const lua::LuaCallbackTableField* items = FindTableField(rewards, "items"); items != nullptr)
    {
        if (items->type != lua::LuaCallbackArgumentType::Table || !items->tableFunctions.empty() ||
            items->tableFields.empty() || items->tableFields.size() > 4)
        {
            return std::nullopt;
        }
        const lua::LuaCallbackArgument list{
            .type        = lua::LuaCallbackArgumentType::Table,
            .tableFields = items->tableFields
        };
        // Reuse the atomic inventory batch payload for settlement's item grants.
        for (std::size_t index = 1; index <= items->tableFields.size(); ++index)
        {
            const lua::LuaCallbackTableField* entry = FindTableIndex(list, static_cast<std::int32_t>(index));
            if (entry == nullptr || entry->type != lua::LuaCallbackArgumentType::Table || !entry->tableFunctions.empty())
            {
                return std::nullopt;
            }
            for (const auto& field : entry->tableFields)
            {
                if (field.key != lua::LuaCallbackTableFieldKey::Name ||
                    (field.name != "itemId" && field.name != "quantity" && field.name != "quality"))
                {
                    return std::nullopt;
                }
            }
            const lua::LuaCallbackArgument row{
                .type        = lua::LuaCallbackArgumentType::Table,
                .tableFields = entry->tableFields
            };
            const auto* itemIdField   = FindTableField(row, "itemId");
            const auto* quantityField = FindTableField(row, "quantity");
            const auto* qualityField  = FindTableField(row, "quality");
            const auto  itemId        = ReadUnsignedIntegerField<std::uint32_t>(itemIdField);
            const auto  quantity      = quantityField == nullptr ? std::optional<std::uint32_t>{ 1 }
                                                                 : ReadUnsignedIntegerField<std::uint32_t>(quantityField);
            const auto  quality       = qualityField == nullptr ? std::optional<std::uint16_t>{ 1 }
                                                                : ReadUnsignedIntegerField<std::uint16_t>(qualityField);
            if (!itemId.has_value() || *itemId == 0 || !quantity.has_value() || *quantity == 0 || quality != 1)
            {
                return std::nullopt;
            }
            action.batchItemIds.push_back(*itemId);
            action.batchQuantities.push_back(*quantity);
            action.batchQualities.push_back(*quality);
        }
    }
    const auto readReward = [&rewards](std::string_view name, std::uint32_t& target)
    {
        const lua::LuaCallbackTableField* field = FindTableField(rewards, name);
        if (field == nullptr)
        {
            return true;
        }
        const std::optional<std::uint32_t> value = ReadUnsignedIntegerField<std::uint32_t>(field);
        if (!value.has_value())
        {
            return false;
        }
        target = *value;
        return true;
    };
    if (!readReward("exp", action.questRewardExp) || !readReward("gil", action.questRewardGil) ||
        !readReward("seal_company", action.questRewardSealCompany) ||
        !readReward("seal_amount", action.questRewardSealAmount))
    {
        return std::nullopt;
    }
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestNextPhaseAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> phase =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!actorId.has_value() || !phase.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::QuestNextPhase;
    action.actorId        = *actorId;
    action.questPhase     = *phase;
    action.questActorName = FindStaticActorName(staticActors, action.actorId);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestIncCounterAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> index =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    std::optional<std::int32_t> amount =
        ReadSignedNumberArgument<std::int32_t>(call.arguments, 2);
    if (!actorId.has_value() || !index.has_value() || !amount.has_value() || *index > 0xFFU)
    {
        // Reject counter indexes that do not fit the wire field.
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::QuestIncCounter;
    action.actorId        = *actorId;
    action.counterIndex   = static_cast<std::uint8_t>(*index);
    action.counterAmount  = *amount;
    action.questActorName = FindStaticActorName(staticActors, action.actorId);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestClearDataAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::QuestClearData;
    action.actorId        = *actorId;
    action.questActorName = FindStaticActorName(staticActors, action.actorId);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestClearFlagsAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::QuestClearFlags;
    action.actorId        = *actorId;
    action.questActorName = FindStaticActorName(staticActors, action.actorId);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestNewNpcLsMsgAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> from =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!actorId.has_value() || !from.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind    = MapLuaRuntimeActionKind::QuestNewNpcLsMsg;
    action.actorId = *actorId;
    action.npcLinkshellId =
        static_cast<std::uint16_t>(std::min(*from, std::uint32_t{ 0xFFFFU }));
    action.questActorName = FindStaticActorName(staticActors, action.actorId);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestNpcLsStepAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    MapLuaRuntimeActionKind                    kind)
{
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    if (!actorId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = kind;
    action.actorId        = *actorId;
    action.questActorName = FindStaticActorName(staticActors, action.actorId);
    return action;
}

std::optional<LuaHandleValue> MapLuaHandleResolver::ResolveQuest(lua::LuaQuestKey key) const
{
    if (const auto local = impl_->LocalPresentation(key))
    {
        return MakeHandleTable({ { "actorId", static_cast<double>(local->PackedQuestId()) }, { "questId", static_cast<double>(local->questId) }, { "variant", static_cast<double>(local->attempt->variant) }, { "generation", std::to_string(local->attempt->generation) }, { "getQuestId", LuaHandleValue::Method("getQuestId") }, { "getDialogueId", LuaHandleValue::Method("getDialogueId") } });
    }
    const CharacterScenarioQuest* quest = nullptr;
    CharacterScenarioQuest        pendingQuest;
    if (impl_->questAdditions.count(key.questId) != 0)
    {
        pendingQuest.questId = static_cast<std::uint32_t>(key.questId);
        quest                = &pendingQuest;
    }
    else if (impl_->questTombstones.count(key.questId) == 0)
    {
        quest = FindSessionScenarioQuest(impl_->context.session, key.characterId, key.questId);
    }
    if (quest == nullptr)
    {
        return std::nullopt;
    }

    std::map<std::string, LuaHandleValue> fields = {
        { "actorId", static_cast<double>(quest->PackedQuestId()) },
        { "actorName", questActorName(impl_->context.staticActors, *quest) },
        // Each lookup builds a fresh handle, so scripts that must remember a
        // pending write across one need the owning character, not the handle.
        { "characterId", static_cast<double>(key.characterId) },
        { "questId", static_cast<double>(quest->questId) },
    };
    for (std::string_view name : { "getQuestId", "getPhase", "getQuestFlag", "getCounter", "getNpcLsFrom", "getNpcLsMsgStep", "clearQuestData", "clearQuestFlags", "saveData", "nextPhase", "setQuestFlag", "incrementCounter", "setCounter", "transition", "settle", "setENpc", "updateENpcs", "onNotice", "newNpcLsMsg", "readNpcLsMsg", "endOfNpcLsMsgs", "getCharVar", "setCharVar", "incrementCharVar" })
    {
        fields.emplace(std::string(name), LuaHandleValue::Method(std::string(name)));
    }
    return LuaHandleValue::Table(std::move(fields));
}

std::optional<LuaHandleValue> MapLuaHandleResolver::CallQuestMethod(
    lua::LuaQuestKey                key,
    std::string_view                name,
    std::span<const LuaHandleValue> arguments) const
{
    if (const auto local = impl_->LocalPresentation(key))
    {
        if (name == "getQuestId" && arguments.empty())
        {
            return static_cast<double>(local->questId);
        }
        if (name == "getDialogueId" && arguments.size() == 1)
        {
            const auto stage       = AsHandleUnsigned<std::uint8_t>(arguments[0]);
            const auto definitions = impl_->context.localGuildlevePublisherDefinitions();
            const auto source      = std::find_if(definitions.begin(), definitions.end(), [&](const auto& row)
                                                  {
                                                 return row.guildleveId == local->questId;
                                                  });
            if (stage && *stage < 4 && source != definitions.end())
            {
                return static_cast<double>(source->unknown[*stage]);
            }
        }
        return std::nullopt;
    }
    const CharacterScenarioQuest* quest = nullptr;
    CharacterScenarioQuest        pendingQuest;
    if (impl_->questAdditions.count(key.questId) != 0)
    {
        pendingQuest.questId = static_cast<std::uint32_t>(key.questId);
        quest                = &pendingQuest;
    }
    else if (impl_->questTombstones.count(key.questId) == 0)
    {
        quest = FindSessionScenarioQuest(impl_->context.session, key.characterId, key.questId);
    }
    if (name == "settle")
    {
        // Validated like transition; rewards are limited to what the native
        // settlement pays in its single transaction.
        if (arguments.size() != 1 || AsHandleTable(arguments.front()) == nullptr)
        {
            return std::nullopt;
        }
        const LuaHandleValue&             specification  = arguments.front();
        const LuaHandleValue*             milestoneValue = FindHandleValueField(specification, "milestone");
        const LuaHandleValue*             causeValue     = FindHandleValueField(specification, "cause");
        const LuaHandleValue*             progValue      = FindHandleValueField(specification, "prog");
        const LuaHandleValue*             fromValue      = progValue == nullptr ? nullptr : FindHandleValueField(*progValue, "from");
        const std::optional<std::string>  milestone      = milestoneValue == nullptr ? std::nullopt : AsHandleString(*milestoneValue);
        const std::optional<std::string>  cause          = causeValue == nullptr ? std::nullopt : AsHandleString(*causeValue);
        const std::optional<std::int32_t> from           = fromValue == nullptr ? std::nullopt : AsHandleSigned<std::int32_t>(*fromValue);
        if (!milestone.has_value() || !cause.has_value() || !from.has_value() ||
            (*cause != "immediate" && *cause != "eventFinish" && *cause != "coroutineComplete") ||
            !BuildQuestTransitionMarkerName(static_cast<std::uint32_t>(key.questId), *milestone).has_value())
        {
            return std::nullopt;
        }
        if (const LuaHandleValue* journalValue = FindHandleValueField(specification, "journal");
            journalValue != nullptr && AsHandleTable(*journalValue) == nullptr)
        {
            return std::nullopt;
        }
        if (const LuaHandleValue* rewardsValue = FindHandleValueField(specification, "rewards"); rewardsValue != nullptr)
        {
            const LuaHandleTable* rewards = AsHandleTable(*rewardsValue);
            if (rewards == nullptr || !rewards->indexedFields.empty())
            {
                return std::nullopt;
            }
            for (const auto& [rewardName, rewardValue] : rewards->fields)
            {
                const bool amount = rewardName == "exp" || rewardName == "gil" || rewardName == "seal_company" ||
                                    rewardName == "seal_amount";
                const bool valid  = rewardName == "consume" ? isQuestConsumedItemList(rewardValue)
                                    : rewardName == "items" ? isQuestRewardItemList(rewardValue)
                                                            : amount && AsHandleUnsigned<std::uint32_t>(rewardValue).has_value();
                if (!valid)
                {
                    return std::nullopt;
                }
            }
        }
        if (impl_->questTombstones.count(key.questId) != 0)
        {
            return LuaHandleValue(std::string("alreadyApplied"));
        }
        if (quest == nullptr)
        {
            return std::nullopt;
        }
        const std::int32_t currentProg =
            impl_->CurrentCharVar(BuildQuestProgVarName(static_cast<std::uint32_t>(key.questId))).value_or(0);
        const std::optional<std::string> markerName =
            BuildQuestTransitionMarkerName(static_cast<std::uint32_t>(key.questId), *milestone);
        // A marker set earlier in this call would make the native settlement
        // complete without paying.
        if (currentProg != *from || impl_->questTransitionMarkers.count(*markerName) != 0)
        {
            return LuaHandleValue(std::string("preconditionFailed"));
        }
        impl_->Record(LuaHandleKey::Quest(key), name, arguments);
        impl_->TombstoneQuest(key.questId);
        return LuaHandleValue(std::string("queued"));
    }
    if (quest == nullptr)
    {
        return std::nullopt;
    }
    if (name == "getQuestId")
    {
        return static_cast<double>(key.questId);
    }
    if (name == "getPhase")
    {
        return static_cast<double>(impl_->questPhases.count(key.questId) != 0
                                       ? impl_->questPhases.at(key.questId)
                                       : quest->currentPhase);
    }
    if (name == "getQuestFlag")
    {
        if (arguments.empty())
        {
            return false;
        }
        const std::optional<std::uint32_t> indexArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 32);
        if (!indexArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t index = *indexArg;
        const std::uint32_t flags = impl_->questFlags.count(key.questId) != 0
                                        ? impl_->questFlags.at(key.questId)
                                        : quest->questFlags;
        return index < 32 && (flags & (1U << index)) != 0;
    }
    if (name == "getCounter")
    {
        if (arguments.empty())
        {
            return 0.0;
        }
        const std::optional<std::uint8_t> indexArg = HandleUnsignedOr<std::uint8_t>(arguments[0], 3);
        if (!indexArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint8_t index = *indexArg;
        if (index >= quest->counters.size())
        {
            return 0.0;
        }
        // Counters live on the same character-keyed CharVar store as named
        // flags; the row (quest->counters) stays declared but unread.
        const std::string variable = BuildQuestCounterVarName(
            static_cast<std::uint32_t>(key.questId), index);
        const auto pending = impl_->characterVars.find(variable);
        if (pending != impl_->characterVars.end())
        {
            return static_cast<double>(pending->second);
        }
        if (std::any_of(
                impl_->characterVarClearedPrefixes.begin(),
                impl_->characterVarClearedPrefixes.end(),
                [&](const std::string& prefix)
                {
                    return HasNamePrefix(variable, prefix);
                }))
        {
            return 0.0;
        }
        if (impl_->context.session.character.has_value())
        {
            const auto& vars  = impl_->context.session.character->vars;
            const auto  found = std::find_if(vars.begin(), vars.end(), [&](const CharacterVar& value)
                                             {
                                                return value.name == variable && !IsCharacterVarExpired(value);
                                             });
            if (found != vars.end())
            {
                return static_cast<double>(found->value);
            }
        }
        return 0.0;
    }
    if (name == "getCharVar")
    {
        // A quest handle is only ever resolved for the session's own
        // character, so its CharVars share the player handle's pending store
        // and read back correctly before any flush.
        if (arguments.empty() || !impl_->context.session.character.has_value())
        {
            return 0.0;
        }
        const std::optional<std::string> variableArg = HandleStringOr(arguments[0], std::string());
        if (!variableArg.has_value())
        {
            return std::nullopt;
        }
        const std::string variable = *variableArg;
        if (IsNativeInventoryReceiptName(variable))
        {
            return 0.0;
        }
        const auto pending = impl_->characterVars.find(variable);
        if (pending != impl_->characterVars.end())
        {
            return static_cast<double>(pending->second);
        }
        if (std::any_of(
                impl_->characterVarClearedPrefixes.begin(),
                impl_->characterVarClearedPrefixes.end(),
                [&](const std::string& prefix)
                {
                    return HasNamePrefix(variable, prefix);
                }))
        {
            return 0.0;
        }
        const auto& vars  = impl_->context.session.character->vars;
        const auto  found = std::find_if(vars.begin(), vars.end(), [&](const CharacterVar& value)
                                         {
                                            return value.name == variable && !IsCharacterVarExpired(value);
                                         });
        return found == vars.end() ? 0.0 : static_cast<double>(found->value);
    }
    if (name == "getNpcLsFrom")
    {
        return static_cast<double>(quest->npcLsFrom);
    }
    if (name == "getNpcLsMsgStep")
    {
        return static_cast<double>(quest->npcLsMsgStep);
    }

    if (name == "transition")
    {
        if (arguments.size() != 1 || AsHandleTable(arguments.front()) == nullptr)
        {
            return std::nullopt;
        }

        const LuaHandleValue&             specification  = arguments.front();
        const LuaHandleValue*             milestoneValue = FindHandleValueField(specification, "milestone");
        const LuaHandleValue*             progValue      = FindHandleValueField(specification, "prog");
        const LuaHandleValue*             causeValue     = FindHandleValueField(specification, "cause");
        const std::optional<std::string>  milestone      = milestoneValue == nullptr
                                                               ? std::nullopt
                                                               : AsHandleString(*milestoneValue);
        const std::optional<std::string>  cause          = causeValue == nullptr
                                                               ? std::nullopt
                                                               : AsHandleString(*causeValue);
        const LuaHandleValue*             fromValue      = progValue == nullptr
                                                               ? nullptr
                                                               : FindHandleValueField(*progValue, "from");
        const LuaHandleValue*             toValue        = progValue == nullptr
                                                               ? nullptr
                                                               : FindHandleValueField(*progValue, "to");
        const std::optional<std::int32_t> from           = fromValue == nullptr
                                                               ? std::nullopt
                                                               : AsHandleSigned<std::int32_t>(*fromValue);
        const std::optional<std::int32_t> to             = toValue == nullptr
                                                               ? std::nullopt
                                                               : AsHandleSigned<std::int32_t>(*toValue);
        if (!milestone.has_value() || !cause.has_value() || !from.has_value() || !to.has_value() ||
            (*cause != "immediate" && *cause != "eventFinish" && *cause != "coroutineComplete"))
        {
            return std::nullopt;
        }

        const std::optional<std::string> markerName = BuildQuestTransitionMarkerName(
            static_cast<std::uint32_t>(key.questId), *milestone);
        if (!markerName.has_value())
        {
            return std::nullopt;
        }

        const std::string  progName    = BuildQuestProgVarName(static_cast<std::uint32_t>(key.questId));
        const std::int32_t currentProg = impl_->CurrentCharVar(progName).value_or(0);

        if (impl_->questTransitionMarkers.count(*markerName) != 0 ||
            impl_->CurrentCharVar(*markerName).value_or(0) != 0)
        {
            return LuaHandleValue(std::string("alreadyApplied"));
        }
        if (currentProg != *from)
        {
            return LuaHandleValue(std::string("preconditionFailed"));
        }
        std::optional<std::uint32_t>                journalPhase;
        std::array<std::optional<std::uint16_t>, 4> journalCounters;
        const LuaHandleValue*                       journalValue = FindHandleValueField(specification, "journal");
        if (journalValue != nullptr)
        {
            if (AsHandleTable(*journalValue) == nullptr)
            {
                return std::nullopt;
            }
            if (const LuaHandleValue* phaseValue = FindHandleValueField(*journalValue, "phase"); phaseValue != nullptr)
            {
                const std::optional<std::uint32_t> phase = AsHandleUnsigned<std::uint32_t>(*phaseValue);
                if (!phase.has_value())
                {
                    return std::nullopt;
                }
                journalPhase = *phase;
            }
            // Script-named flags use CharVars; transition specs reject journal.flags.
            if (FindHandleValueField(*journalValue, "flags") != nullptr)
            {
                return std::nullopt;
            }
            if (const LuaHandleValue* countersValue = FindHandleValueField(*journalValue, "counters"); countersValue != nullptr)
            {
                const LuaHandleTable* counters = AsHandleTable(*countersValue);
                if (counters == nullptr)
                {
                    return std::nullopt;
                }
                for (const auto& [counterIndex, ignored] : counters->indexedFields)
                {
                    static_cast<void>(ignored);
                    if (counterIndex < 0 || counterIndex >= 4)
                    {
                        return std::nullopt;
                    }
                }
                if (!counters->fields.empty())
                {
                    return std::nullopt;
                }
                for (std::uint8_t index = 0; index < 4; ++index)
                {
                    const LuaHandleValue* value = findTableIndex(*countersValue, index);
                    if (value != nullptr)
                    {
                        const std::optional<std::uint16_t> counter = AsHandleUnsigned<std::uint16_t>(*value);
                        if (!counter.has_value())
                        {
                            return std::nullopt;
                        }
                        journalCounters[index] = *counter;
                    }
                }
            }
        }

        impl_->characterVars[progName] = *to;
        impl_->questTransitionMarkers.insert(*markerName);
        if (journalPhase.has_value())
        {
            impl_->questPhases[key.questId] = *journalPhase;
        }
        for (std::uint8_t index = 0; index < journalCounters.size(); ++index)
        {
            if (journalCounters[index].has_value())
            {
                // Counters land on the CharVar read by getCounter. The row
                // overlay remains declared but unread.
                impl_->questCounters[{ key.questId, index }]         = *journalCounters[index];
                impl_->characterVars[BuildQuestCounterVarName(
                    static_cast<std::uint32_t>(key.questId), index)] = *journalCounters[index];
            }
        }

        impl_->Record(LuaHandleKey::Quest(key), name, arguments);
        return LuaHandleValue(std::string("applied"));
    }

    if (name == "nextPhase")
    {
        const std::uint32_t                current = impl_->questPhases.count(key.questId) != 0
                                                         ? impl_->questPhases.at(key.questId)
                                                         : quest->currentPhase;
        const std::optional<std::uint32_t> phase =
            arguments.empty() ? std::optional<std::uint32_t>(current + 1)
                              : HandleUnsignedOr<std::uint32_t>(arguments.front(), current + 1);
        if (!phase.has_value())
        {
            return std::nullopt;
        }
        impl_->questPhases[key.questId] = *phase;
    }
    else if (name == "setQuestFlag" && arguments.size() >= 2)
    {
        const std::optional<std::uint32_t> indexArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 32);
        if (!indexArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t       index    = *indexArg;
        const std::optional<bool> valueArg = HandleBooleanOr(arguments[1], false);
        if (index >= 32 || !valueArg.has_value())
        {
            return std::nullopt;
        }
        const bool    value            = *valueArg;
        std::uint32_t flags            = impl_->questFlags.count(key.questId) != 0
                                             ? impl_->questFlags.at(key.questId)
                                             : quest->questFlags;
        flags                          = value ? flags | (1U << index) : flags & ~(1U << index);
        impl_->questFlags[key.questId] = flags;
    }
    else if ((name == "incrementCounter" || name == "setCounter") && arguments.size() >= 2)
    {
        const std::optional<std::uint8_t> indexArg = HandleUnsignedOr<std::uint8_t>(arguments[0], 3);
        if (!indexArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint8_t                index  = *indexArg;
        const std::optional<std::int32_t> amount = AsHandleSigned<std::int32_t>(arguments[1]);
        if (index >= quest->counters.size() || !amount.has_value())
        {
            return std::nullopt;
        }
        const std::string variable = BuildQuestCounterVarName(
            static_cast<std::uint32_t>(key.questId), index);
        double current = 0.0;
        if (name == "incrementCounter")
        {
            const std::array<LuaHandleValue, 1> readArgs = { arguments[0] };
            current                                      = AsHandleNumber(CallQuestMethod(key, "getCounter", readArgs).value()).value_or(0.0);
        }
        impl_->characterVars[variable] = name == "incrementCounter"
                                             ? static_cast<std::uint16_t>(current + *amount)
                                             : static_cast<std::uint16_t>(*amount);
    }
    else if (name == "setCharVar" && arguments.size() >= 2)
    {
        const std::optional<std::string>  variable = AsHandleString(arguments[0]);
        const std::optional<std::int32_t> value    = AsHandleSigned<std::int32_t>(arguments[1]);
        // The expiry is validated like the recorded decoder does, so a dropped write never reaches the projection.
        const std::optional<std::uint32_t> expiry =
            arguments.size() > 2 ? HandleUnsignedOr<std::uint32_t>(arguments[2], 0U) : std::optional<std::uint32_t>(0U);
        if (!variable.has_value() || !value.has_value() || !expiry.has_value())
        {
            return std::nullopt;
        }
        impl_->characterVars[*variable] = *value;
    }
    else if (name == "incrementCharVar" && !arguments.empty())
    {
        const std::optional<std::string> variable = AsHandleString(arguments[0]);
        // An omitted or nil delta is one, as in the recorded decoder.
        const std::optional<std::int32_t> amount =
            arguments.size() > 1 ? HandleSignedOr<std::int32_t>(arguments[1], 1) : std::optional<std::int32_t>(1);
        if (!variable.has_value() || !amount.has_value())
        {
            return std::nullopt;
        }
        const std::array<LuaHandleValue, 1> readArgs = { *variable };
        const double                        current  = AsHandleNumber(CallQuestMethod(key, "getCharVar", readArgs).value()).value_or(0.0);
        impl_->characterVars[*variable]              = static_cast<std::int32_t>(current + *amount);
    }
    else if (name == "clearQuestData" || name == "clearQuestFlags")
    {
        if (name == "clearQuestData")
        {
            impl_->questPhases[key.questId] = 0;
            for (std::uint8_t index = 0; index < quest->counters.size(); ++index)
            {
                impl_->questCounters[{ key.questId, index }] = 0;
            }
            // Every quest var (Prog, flags, counters, milestones) lives on
            // the Quest[<id>] CharVar prefix; the saved clear zeroes the
            // whole prefix, so the overlay must agree for same-frame reads.
            const std::string questPrefix =
                BuildQuestVarPrefix(static_cast<std::uint32_t>(key.questId));
            impl_->characterVarClearedPrefixes.insert(questPrefix);
            for (auto it = impl_->characterVars.begin();
                 it != impl_->characterVars.end();)
            {
                it = HasNamePrefix(it->first, questPrefix)
                         ? impl_->characterVars.erase(it)
                         : ++it;
            }
        }
        impl_->questFlags[key.questId] = 0;
    }

    if (name == "setCharVar" || name == "incrementCharVar")
    {
        // A CharVar write belongs to the character; recording it against the
        // quest would apply the quest's stale-identity check to a player write.
        // Counter calls stay Quest-keyed: their saved actions need the quest id.
        impl_->Record(
            LuaHandleKey::Entity({ impl_->context.session.character.has_value()
                                       ? impl_->context.session.character->id
                                       : 0 }),
            name,
            arguments);
        return LuaHandleValue();
    }

    impl_->Record(LuaHandleKey::Quest(key), name, arguments);
    return LuaHandleValue();
}

ArmResult CallEntityScope::CallQuestQueryArms() const
{
    if (name == "getQuest")
    {
        if (arguments.empty())
        {
            return LuaHandleValue();
        }
        std::uint64_t questId = 0;
        if (std::holds_alternative<double>(arguments[0].value))
        {
            const std::optional<std::uint64_t> numericId = AsHandleUnsigned<std::uint64_t>(arguments[0]);
            if (!numericId.has_value())
            {
                return std::nullopt;
            }
            questId = *numericId;
        }
        else if (!IsHandleNil(arguments[0]) && !std::holds_alternative<std::string>(arguments[0].value))
        {
            return std::nullopt;
        }
        if (questId == 0)
        {
            const std::optional<std::string> actorName = AsHandleString(arguments[0]);
            if (actorName.has_value())
            {
                const auto actor = std::find_if(
                    impl_->context.staticActors.begin(), impl_->context.staticActors.end(), [&](const MapLuaStaticActorEntry& entry)
                    {
                        return entry.actorName == *actorName;
                    });
                if (actor != impl_->context.staticActors.end())
                {
                    questId = actor->actorId & kQuestIdMask;
                }
            }
        }
        const bool pending = impl_->questAdditions.count(questId) != 0;
        return (pending ||
                (impl_->questTombstones.count(questId) == 0 &&
                 FindSessionScenarioQuest(session, character->id, questId) != nullptr))
                   ? std::optional<LuaHandleValue>(LuaHandleValue::Reference(
                         LuaHandleKey::Quest({ character->id, questId })))
                   : std::optional<LuaHandleValue>(LuaHandleValue());
    }
    if (name == "hasQuest")
    {
        if (arguments.empty())
        {
            return false;
        }
        const std::optional<LuaHandleValue> result = CallEntityMethod(key, "getQuest", arguments);
        if (!result.has_value())
        {
            return std::nullopt;
        }
        return !result->IsNil();
    }
    if (name == "hasCompletedQuest")
    {
        if (arguments.empty())
        {
            return false;
        }
        const std::optional<std::uint32_t> questIdArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!questIdArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t questId = *questIdArg;
        return std::find(character->completedQuests.begin(), character->completedQuests.end(), questId) !=
               character->completedQuests.end();
    }

    return {};
}

ArmResult CallEntityScope::CallQuestArms() const
{
    if (name == "addQuest" && arguments.size() == 2 && AsHandleTable(arguments[1]) != nullptr)
    {
        // The options table couples acceptance with the recruit induction in one
        // native transaction; recruitCompany is the only option.
        const LuaHandleTable*              options    = AsHandleTable(arguments[1]);
        const LuaHandleValue*              value      = FindHandleValueField(arguments[1], "recruitCompany");
        const std::optional<std::uint32_t> company    = value == nullptr ? std::nullopt : AsHandleUnsigned<std::uint32_t>(*value);
        const std::optional<std::uint64_t> questIdArg = HandleUnsignedOr<std::uint64_t>(arguments.front(), 0);
        if (!questIdArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint64_t questId = *questIdArg;
        const MapSession*   target  = key.actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(key.actorId)) : nullptr;
        if (options->fields.size() != 1 || !options->indexedFields.empty() || !company || *company < 1U || *company > 3U ||
            questId == 0 || questId > kQuestIdMask || target == nullptr || !target->character || !impl_->EntityExists(key))
        {
            return std::nullopt;
        }
        const std::optional<LuaHandleValue> active = CallEntityMethod(key, "getQuest", arguments.first(1));
        if (active.has_value() && !active->IsNil())
        {
            return true;
        }
        CharacterCore admission;
        admission.gcCurrent = impl_->GrandCompany(*target->character).gcCurrent;
        if (!IsValidGrandCompanyRecruit(admission, *company))
        {
            return false;
        }
        // Recorded anyway so the native apply sends the refusal in order.
        if (impl_->QuestJournalFull(questId))
        {
            impl_->Record(LuaHandleKey::Entity(key), name, arguments);
            return false;
        }
        impl_->AddQuestAddition(questId);
        auto& rank = impl_->PendingGrandCompany(*target->character).Rank(*company);
        if (rank == 0U)
        {
            rank = 127U;
        }
        const std::string prefix = BuildQuestVarPrefix(static_cast<std::uint32_t>(questId));
        impl_->characterVarClearedPrefixes.insert(prefix);
        for (auto it = impl_->characterVars.begin(); it != impl_->characterVars.end();)
        {
            it = HasNamePrefix(it->first, prefix) ? impl_->characterVars.erase(it) : ++it;
        }
        impl_->Record(LuaHandleKey::Entity(key), name, arguments);
        return true;
    }
    if (name == "addQuest" && !arguments.empty())
    {
        std::uint64_t questId = 0;
        if (std::holds_alternative<double>(arguments.front().value))
        {
            const std::optional<std::uint64_t> numericId = AsHandleUnsigned<std::uint64_t>(arguments.front());
            if (!numericId.has_value())
            {
                return std::nullopt;
            }
            questId = *numericId;
        }
        else if (!IsHandleNil(arguments.front()) && !std::holds_alternative<std::string>(arguments.front().value) &&
                 !std::holds_alternative<lua::LuaHandleReference>(arguments.front().value))
        {
            return std::nullopt;
        }
        if (questId == 0)
        {
            if (const std::optional<std::string> actorName = AsHandleString(arguments.front());
                actorName.has_value())
            {
                const auto found = std::find_if(
                    impl_->context.staticActors.begin(), impl_->context.staticActors.end(), [&](const MapLuaStaticActorEntry& actor)
                    {
                        return actor.actorName == *actorName;
                    });
                if (found != impl_->context.staticActors.end())
                {
                    questId = found->actorId & kQuestIdMask;
                }
            }
        }
        if (const auto* reference = std::get_if<lua::LuaHandleReference>(
                &arguments.front().value))
        {
            if (reference->key.kind == lua::LuaHandleKind::Quest)
            {
                questId = reference->key.quest.questId;
            }
            else if (reference->key.kind == lua::LuaHandleKind::Entity)
            {
                questId = reference->key.entity.actorId & kQuestIdMask;
            }
        }
        if (questId != 0)
        {
            if (impl_->QuestJournalFull(questId))
            {
                impl_->Record(LuaHandleKey::Entity(key), name, arguments);
                return false;
            }
            impl_->AddQuestAddition(questId);
        }
    }

    if ((name == "completeQuest" || name == "abandonQuest") &&
        !arguments.empty())
    {
        const auto questIdFromArgument = [&](const LuaHandleValue& argument)
            -> std::optional<std::uint64_t>
        {
            if (const std::optional<std::uint64_t> numeric =
                    AsHandleUnsigned<std::uint64_t>(argument))
            {
                return *numeric & kQuestIdMask;
            }
            if (const lua::LuaHandleReference* reference =
                    std::get_if<lua::LuaHandleReference>(&argument.value))
            {
                if (reference->key.kind == lua::LuaHandleKind::Quest)
                {
                    return reference->key.quest.questId & kQuestIdMask;
                }
                if (reference->key.kind == lua::LuaHandleKind::Entity)
                {
                    return reference->key.entity.actorId & kQuestIdMask;
                }
            }
            const std::optional<std::string> actorName = AsHandleString(argument);
            if (!actorName.has_value())
            {
                return std::nullopt;
            }
            const auto found = std::find_if(
                impl_->context.staticActors.begin(), impl_->context.staticActors.end(), [&](const MapLuaStaticActorEntry& entry)
                {
                    return entry.actorName == *actorName;
                });
            return found == impl_->context.staticActors.end()
                       ? std::nullopt
                       : std::optional<std::uint64_t>(found->actorId & kQuestIdMask);
        };

        const std::optional<std::uint64_t> oldQuestId =
            questIdFromArgument(arguments.front());
        if (oldQuestId.has_value())
        {
            impl_->TombstoneQuest(*oldQuestId);
        }
    }

    return {};
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestSetFlagAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    bool                                       targeted)
{
    std::uint32_t                targetCharacterId = 0;
    const std::size_t            offset            = targeted ? ReadTargetCharacter(call.arguments, targetCharacterId) : 0;
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, offset);
    std::optional<std::uint32_t> flagIndex =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, offset + 1);
    std::optional<bool> value = ReadBooleanArgument(call.arguments, offset + 2);
    if (!actorId.has_value() || !flagIndex.has_value() || !value.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::QuestSetFlag;
    action.targetCharacterId = targetCharacterId;
    action.actorId           = *actorId;
    action.questFlagIndex    = *flagIndex;
    action.questFlagValue    = *value;
    action.questActorName    = FindStaticActorName(staticActors, action.actorId);
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeQuestSetCounterAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    bool                                       targeted)
{
    std::uint32_t                targetCharacterId = 0;
    const std::size_t            offset            = targeted ? ReadTargetCharacter(call.arguments, targetCharacterId) : 0;
    std::optional<std::uint32_t> actorId =
        ReadActorIdOrNumberArgument(call.arguments, offset);
    std::optional<std::uint32_t> index =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, offset + 1);
    std::optional<std::uint32_t> value =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, offset + 2);
    if (!actorId.has_value() || !index.has_value() || !value.has_value() || *index > 0xFFU)
    {
        // Reject counter indexes that do not fit the wire field.
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind              = MapLuaRuntimeActionKind::QuestSetCounter;
    action.targetCharacterId = targetCharacterId;
    action.actorId           = *actorId;
    action.counterIndex      = static_cast<std::uint8_t>(*index);
    action.counterValue      = static_cast<std::uint16_t>(std::min(*value, std::uint32_t{ 0xFFFFU }));
    action.questActorName    = FindStaticActorName(staticActors, action.actorId);
    return action;
}

// Takes a bare quest id: a completed quest has no journal handle to pass.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerRemoveCompletedQuestAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    std::optional<std::uint32_t> questId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (!questId.has_value())
    {
        return std::nullopt;
    }

    const std::uint32_t maskedQuestId = *questId & kQuestIdMask;
    const std::uint32_t packedActorId = kCharacterScenarioQuestPrefix | maskedQuestId;
    if (maskedQuestId == 0 || !IsQuestStaticActorId(staticActors, packedActorId))
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::PlayerRemoveCompletedQuest;
    action.questId        = maskedQuestId;
    action.actorId        = packedActorId;
    action.questActorName = FindStaticActorName(staticActors, action.actorId);
    return action;
}

namespace
{

inline constexpr std::string_view kQuestSetEnpcFunction     = "setENpc";
inline constexpr std::string_view kQuestUpdateEnpcsFunction = "updateENpcs";
inline constexpr std::string_view kQuestOnNoticeFunction    = "onNotice";

} // namespace

[[nodiscard]] std::vector<lua::LuaCallbackQuestLookupEntry> MakeQuestLookupEntries(
    const MapSession&                          session,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    if (!session.character.has_value())
    {
        return {};
    }

    const CharacterCore&                          character = *session.character;
    std::vector<lua::LuaCallbackQuestLookupEntry> entries;
    entries.reserve(character.scenarioQuests.size());

    for (const CharacterScenarioQuest& quest : character.scenarioQuests)
    {
        lua::LuaCallbackQuestLookupEntry entry;
        entry.actorId      = quest.PackedQuestId();
        entry.name         = FindStaticActorName(staticActors, entry.actorId);
        entry.questId      = quest.questId;
        entry.currentPhase = quest.currentPhase;
        entry.questFlags   = quest.questFlags;
        entry.counters     = quest.counters;
        entry.npcLsFrom    = quest.npcLsFrom;
        entry.npcLsMsgStep = quest.npcLsMsgStep;
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestNextPhaseFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestTransitionFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestSettleFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestSetQuestFlagFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestIncCounterFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestSetCounterFunction));
        // NPC linkshell calls share the quest lookup object's scratch state.
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestNewNpcLsMsgFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestReadNpcLsMsgFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestEndNpcLsMsgsFunction));
        // Quest lookup objects may request an ENpc rebroadcast.
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestUpdateEnpcsFunction));
        // Quest lookup clears record saved resets instead of nil calls.
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestClearQuestDataFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestClearQuestFlagsFunction));
        entries.push_back(std::move(entry));
    }

    return entries;
}

[[nodiscard]] std::vector<lua::LuaCallbackQuestLookupEntry>
MakeQuestTemplateLookupEntries(const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    std::vector<lua::LuaCallbackQuestLookupEntry> entries;
    entries.reserve(staticActors.size());
    for (const MapLuaStaticActorEntry& actor : staticActors)
    {
        lua::LuaCallbackQuestLookupEntry entry;
        entry.actorId      = actor.actorId;
        entry.name         = actor.actorName;
        entry.questId      = actor.actorId & kQuestIdMask;
        entry.currentPhase = 0;
        entry.questFlags   = 0;
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestNextPhaseFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestTransitionFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestSetQuestFlagFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestIncCounterFunction));
        entry.globalCallFunctionNamesWithActorId.push_back(
            std::string(kQuestSetCounterFunction));
        entries.push_back(std::move(entry));
    }

    return entries;
}

// Derive-only hooks suppress counter and phase mirrors with no saved action.
// Flag mirrors remain unconditional.
void TranslateQuestLuaCommandsFromRecordedCalls(
    LuaCommandQueue&                                      queue,
    const std::vector<lua::LuaCallbackTableRecordedCall>& recordedCalls,
    std::uint32_t                                         playerId,
    bool                                                  includeStateMirrors)
{
    for (const lua::LuaCallbackTableRecordedCall& call : recordedCalls)
    {
        if (call.name == kQuestSetQuestFlagFunction)
        {
            std::optional<std::uint32_t> questActorId =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            std::optional<std::uint32_t> flagIndex =
                ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            std::optional<bool> value = ReadBooleanArgument(call.arguments, 2);
            if (!questActorId.has_value() || !flagIndex.has_value() || !value.has_value())
            {
                continue;
            }

            LuaCommandQuestSetFlagMirror mirror;
            mirror.playerId  = playerId;
            mirror.questId   = QuestIdFromActorId(*questActorId);
            mirror.flagIndex = *flagIndex;
            mirror.value     = *value;
            queue.Push(mirror);
        }
        else if (includeStateMirrors && call.name == kQuestIncCounterFunction)
        {
            std::optional<std::uint32_t> questActorId =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            std::optional<std::uint32_t> counterIndex =
                ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            std::optional<std::int32_t> amount =
                ReadSignedNumberArgument<std::int32_t>(call.arguments, 2);
            // Mirror only counter writes accepted by the saved action.
            if (!questActorId.has_value() || !counterIndex.has_value() || !amount.has_value() ||
                *counterIndex > 0xFFU)
            {
                continue;
            }

            LuaCommandQuestIncCounterMirror mirror;
            mirror.playerId     = playerId;
            mirror.questId      = QuestIdFromActorId(*questActorId);
            mirror.counterIndex = *counterIndex;
            mirror.amount       = *amount;
            queue.Push(mirror);
        }
        else if (includeStateMirrors && call.name == kQuestSetCounterFunction)
        {
            std::optional<std::uint32_t> questActorId =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            std::optional<std::uint32_t> counterIndex =
                ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            std::optional<std::uint32_t> value =
                ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
            // Mirror only counter writes accepted by the saved action.
            if (!questActorId.has_value() || !counterIndex.has_value() || !value.has_value() ||
                *counterIndex > 0xFFU)
            {
                continue;
            }

            LuaCommandQuestSetCounterMirror mirror;
            mirror.playerId     = playerId;
            mirror.questId      = QuestIdFromActorId(*questActorId);
            mirror.counterIndex = *counterIndex;
            mirror.value =
                static_cast<std::uint16_t>(std::min(*value, std::uint32_t{ 0xFFFFU }));
            queue.Push(mirror);
        }
        else if (includeStateMirrors && call.name == kQuestNextPhaseFunction)
        {
            std::optional<std::uint32_t> questActorId =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            std::optional<std::uint32_t> phase =
                ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            if (!questActorId.has_value() || !phase.has_value())
            {
                continue;
            }

            LuaCommandQuestNextPhaseMirror mirror;
            mirror.playerId = playerId;
            mirror.questId  = QuestIdFromActorId(*questActorId);
            mirror.phase    = *phase;
            queue.Push(mirror);
        }
        else if (call.name == kQuestSetEnpcFunction)
        {
            std::optional<std::uint32_t> questActorId =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            std::optional<std::uint32_t> actorClassId =
                ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
            std::optional<std::uint32_t> flag =
                ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 2);
            if (!questActorId.has_value() || !actorClassId.has_value() || !flag.has_value())
            {
                continue;
            }

            LuaCommandQuestSetEnpc command;
            command.playerId     = playerId;
            command.questId      = QuestIdFromActorId(*questActorId);
            command.actorClassId = *actorClassId;
            command.flag         = static_cast<std::uint8_t>(*flag & 0xFFU);
            command.isTalkEnabled =
                ReadBooleanArgument(call.arguments, 3).value_or(true);
            command.isEmoteEnabled =
                ReadBooleanArgument(call.arguments, 4).value_or(false);
            command.isPushEnabled =
                ReadBooleanArgument(call.arguments, 5).value_or(false);
            command.uniqueId = ReadStringArgument(call.arguments, 6).value_or(std::string{});
            queue.Push(command);
        }
        else if (call.name == kQuestUpdateEnpcsFunction)
        {
            std::optional<std::uint32_t> questActorId =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            if (!questActorId.has_value())
            {
                continue;
            }

            LuaCommandQuestUpdateEnpcs command;
            command.playerId = playerId;
            command.questId  = QuestIdFromActorId(*questActorId);
            queue.Push(command);
        }
        else if (call.name == kQuestOnNoticeFunction)
        {
            std::optional<std::uint32_t> questActorId =
                ReadActorIdOrNumberArgument(call.arguments, 0);
            if (!questActorId.has_value())
            {
                continue;
            }

            LuaCommandQuestOnNotice command;
            command.playerId = playerId;
            command.questId  = QuestIdFromActorId(*questActorId);
            queue.Push(command);
        }
    }
}

namespace
{

[[nodiscard]] std::string toLowerAscii(std::string value)
{
    std::transform(
        value.begin(),
        value.end(),
        value.begin(),
        [](unsigned char c)
        {
            return static_cast<char>(std::tolower(c));
        });
    return value;
}

} // namespace

[[nodiscard]] const MapLuaStaticActorEntry* FindStaticActorByName(
    const std::vector<MapLuaStaticActorEntry>& staticActors,
    std::string_view                           actorName)
{
    const std::string normalizedName = toLowerAscii(std::string(actorName));
    const auto        found          = std::find_if(
        staticActors.begin(),
        staticActors.end(),
        [&normalizedName](const MapLuaStaticActorEntry& actor)
        {
            return toLowerAscii(actor.actorName) == normalizedName;
        });
    if (found == staticActors.end())
    {
        return nullptr;
    }

    return &*found;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerAddQuestAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::PlayerAddQuest;
    if (call.arguments.size() >= 2 && call.arguments[1].type == lua::LuaCallbackArgumentType::Table)
    {
        // The options table form is the coupled acceptance; recruitCompany is its only key.
        const lua::LuaCallbackArgument&    options = call.arguments[1];
        const lua::LuaCallbackTableField*  company = FindTableField(options, "recruitCompany");
        const std::optional<std::uint32_t> value   = company == nullptr ? std::nullopt : ReadUnsignedIntegerField<std::uint32_t>(company);
        if (options.tableFields.size() != 1 || !options.tableFunctions.empty() || !value.has_value() ||
            *value < 1 || *value > 3)
        {
            return std::nullopt;
        }
        action.questRecruitCompany = *value;
    }
    else
    {
        action.questSilent = ReadBooleanArgument(call.arguments, 1).value_or(false);
    }

    std::optional<std::uint32_t> actorIdArg = ReadActorIdArgument(call.arguments, 0);
    if (actorIdArg.has_value())
    {
        const std::uint32_t maskedQuestId = *actorIdArg & kQuestIdMask;
        if (maskedQuestId != 0 && IsQuestStaticActorId(staticActors, *actorIdArg))
        {
            action.questId        = maskedQuestId;
            action.actorId        = kCharacterScenarioQuestPrefix | maskedQuestId;
            action.questActorName = FindStaticActorName(staticActors, action.actorId);
            return action;
        }
    }

    std::optional<std::uint32_t> questId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (questId.has_value())
    {
        const std::uint32_t packedActorId =
            kCharacterScenarioQuestPrefix | (*questId & kQuestIdMask);
        if (*questId == 0 || *questId > kQuestIdMask ||
            !IsQuestStaticActorId(staticActors, packedActorId))
        {
            return std::nullopt;
        }

        action.questId        = *questId;
        action.actorId        = packedActorId;
        action.questActorName = FindStaticActorName(staticActors, action.actorId);
        return action;
    }

    std::optional<std::string> questName = ReadStringArgument(call.arguments, 0);
    if (!questName.has_value())
    {
        return std::nullopt;
    }

    const MapLuaStaticActorEntry* actor =
        FindStaticActorByName(staticActors, *questName);
    if (actor == nullptr)
    {
        return std::nullopt;
    }

    action.actorId        = actor->actorId;
    action.questId        = actor->actorId & kQuestIdMask;
    action.questActorName = actor->actorName;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerCompleteQuestAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::PlayerCompleteQuest;

    std::optional<std::uint32_t> actorIdArg = ReadActorIdArgument(call.arguments, 0);
    if (actorIdArg.has_value())
    {
        const std::uint32_t maskedQuestId = *actorIdArg & kQuestIdMask;
        if (maskedQuestId != 0 && IsQuestStaticActorId(staticActors, *actorIdArg))
        {
            action.questId        = maskedQuestId;
            action.actorId        = kCharacterScenarioQuestPrefix | maskedQuestId;
            action.questActorName = FindStaticActorName(staticActors, action.actorId);
            return action;
        }
    }

    std::optional<std::uint32_t> questId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (questId.has_value())
    {
        const std::uint32_t packedActorId =
            kCharacterScenarioQuestPrefix | (*questId & kQuestIdMask);
        if (*questId == 0 || *questId > kQuestIdMask ||
            !IsQuestStaticActorId(staticActors, packedActorId))
        {
            return std::nullopt;
        }

        action.questId        = *questId;
        action.actorId        = packedActorId;
        action.questActorName = FindStaticActorName(staticActors, action.actorId);
        return action;
    }

    std::optional<std::string> questName = ReadStringArgument(call.arguments, 0);
    if (!questName.has_value())
    {
        return std::nullopt;
    }

    const MapLuaStaticActorEntry* actor =
        FindStaticActorByName(staticActors, *questName);
    if (actor == nullptr)
    {
        return std::nullopt;
    }

    action.actorId        = actor->actorId;
    action.questId        = actor->actorId & kQuestIdMask;
    action.questActorName = actor->actorName;
    return action;
}

// Both abandon names remove an active quest without completing it.
[[nodiscard]] std::optional<MapLuaRuntimeAction> MakePlayerAbandonQuestAction(
    const lua::LuaCallbackTableRecordedCall&   call,
    const std::vector<MapLuaStaticActorEntry>& staticActors)
{
    MapLuaRuntimeAction action;
    action.kind = MapLuaRuntimeActionKind::PlayerAbandonQuest;

    std::optional<std::uint32_t> actorIdArg = ReadActorIdArgument(call.arguments, 0);
    if (actorIdArg.has_value())
    {
        const std::uint32_t maskedQuestId = *actorIdArg & kQuestIdMask;
        if (maskedQuestId != 0 && IsQuestStaticActorId(staticActors, *actorIdArg))
        {
            action.questId        = maskedQuestId;
            action.actorId        = kCharacterScenarioQuestPrefix | maskedQuestId;
            action.questActorName = FindStaticActorName(staticActors, action.actorId);
            return action;
        }
    }

    std::optional<std::uint32_t> questId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 0);
    if (questId.has_value())
    {
        const std::uint32_t packedActorId =
            kCharacterScenarioQuestPrefix | (*questId & kQuestIdMask);
        if (*questId == 0 || *questId > kQuestIdMask ||
            !IsQuestStaticActorId(staticActors, packedActorId))
        {
            return std::nullopt;
        }

        action.questId        = *questId;
        action.actorId        = packedActorId;
        action.questActorName = FindStaticActorName(staticActors, action.actorId);
        return action;
    }

    std::optional<std::string> questName = ReadStringArgument(call.arguments, 0);
    if (!questName.has_value())
    {
        return std::nullopt;
    }

    const MapLuaStaticActorEntry* actor =
        FindStaticActorByName(staticActors, *questName);
    if (actor == nullptr)
    {
        return std::nullopt;
    }

    action.actorId        = actor->actorId;
    action.questId        = actor->actorId & kQuestIdMask;
    action.questActorName = actor->actorName;
    return action;
}

} // namespace bahamut::map
