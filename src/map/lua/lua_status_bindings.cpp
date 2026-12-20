#include "lua_status_bindings.h"

#include "lua_handle_resolver_internal.h"

#include "actor/character_state.h"
#include "actor/status_effect.h"
#include "actor/status_effect_catalog.h"
#include "actor/status_effect_container.h"
#include "lua/lua_handles.h"
#include "lua/lua_host.h"
#include "lua_binding_arguments.h"
#include "lua_handle_resolver.h"
#include "lua_runtime.h"
#include "map_session_container.h"
#include "session_lifecycle.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <random>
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

[[nodiscard]] std::optional<std::uint32_t> statusEffectIdArgument(
    const LuaHandleValue& value)
{
    if (const auto* reference = std::get_if<lua::LuaHandleReference>(&value.value);
        reference != nullptr && reference->key.kind == lua::LuaHandleKind::Status)
    {
        return static_cast<std::uint32_t>(reference->key.status.statusEffectId);
    }
    return AsHandleUnsigned<std::uint32_t>(value);
}

// One row per effect in storage ID order. A permanent effect has no remaining
// time and an effect without a tick schedule has no next tick; both read zero.
[[nodiscard]] LuaHandleValue makeStatusEffectsArray(std::span<const StatusEffect> effects)
{
    const auto                                            nowMillis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                                                                     std::chrono::system_clock::now().time_since_epoch())
                                                                                                     .count());
    std::vector<std::pair<std::uint32_t, LuaHandleValue>> rows;
    rows.reserve(effects.size());
    for (const StatusEffect& effect : effects)
    {
        const CharacterStatusEffect row       = effect.ToCharacterRow();
        const std::uint64_t         expiresAt = effect.ExpiresAt();
        const std::uint64_t         nextTick  = effect.NextTickAt();
        const bool                  running   = !effect.IsPermanent() && expiresAt > nowMillis;
        const bool                  ticking   = effect.HasTickSchedule() && nextTick > nowMillis;
        rows.emplace_back(
            row.statusId,
            LuaHandleValue::Table({
                { "id", static_cast<double>(row.statusId) },
                { "statusId", static_cast<double>(row.ClientStatusId().value_or(0)) },
                { "tier", static_cast<double>(effect.tier) },
                { "magnitude", static_cast<double>(effect.magnitude) },
                { "remainingMs", static_cast<double>(running ? expiresAt - nowMillis : 0U) },
                { "nextTickMs", static_cast<double>(ticking ? nextTick - nowMillis : 0U) },
                { "sourceActorId", static_cast<double>(effect.sourceActorId) },
            }));
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto& lhs, const auto& rhs)
                     {
                         return lhs.first < rhs.first;
                     });
    std::vector<LuaHandleValue> elements;
    elements.reserve(rows.size());
    for (auto& row : rows)
    {
        elements.push_back(std::move(row.second));
    }
    return MakeArray(std::move(elements));
}

} // namespace

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeStatusEffectAddAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::size_t   argumentOffset = 0;
    std::uint32_t actorId        = characterId;
    // A routed owner is typed as an actor; six arguments only fit a routed add.
    if (call.arguments.size() >= 6 ||
        (call.arguments.size() >= 2 &&
         call.arguments.front().type == lua::LuaCallbackArgumentType::ActorId))
    {
        const std::optional<std::uint32_t> routedActorId =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!routedActorId.has_value())
        {
            return std::nullopt;
        }
        actorId        = *routedActorId;
        argumentOffset = 1;
    }
    std::optional<std::uint32_t> statusEffectId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, argumentOffset);
    if (!statusEffectId.has_value() || actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                     = MapLuaRuntimeActionKind::StatusEffectAdd;
    action.actorId                  = actorId;
    action.statusEffectId           = *statusEffectId;
    const std::size_t argumentCount = call.arguments.size() - argumentOffset;

    if (argumentCount >= 5)
    {
        const std::optional<std::uint8_t> statusTierValue =
            ReadOptionalUnsignedArgument<std::uint8_t>(call.arguments, argumentOffset + 1, static_cast<std::uint8_t>(0));
        if (!statusTierValue.has_value())
        {
            return std::nullopt;
        }
        action.statusTier = *statusTierValue;
        const std::optional<std::uint64_t> statusMagnitudeValue =
            ReadOptionalUnsignedArgument<std::uint64_t>(call.arguments, argumentOffset + 2, static_cast<std::uint64_t>(0));
        if (!statusMagnitudeValue.has_value())
        {
            return std::nullopt;
        }
        action.statusMagnitude = *statusMagnitudeValue;
        const std::optional<std::uint32_t> statusDurationValue =
            ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, argumentOffset + 3, static_cast<std::uint32_t>(0));
        if (!statusDurationValue.has_value())
        {
            return std::nullopt;
        }
        action.statusDuration = *statusDurationValue;
        const std::optional<std::uint32_t> statusTickValue =
            ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, argumentOffset + 4, static_cast<std::uint32_t>(0));
        if (!statusTickValue.has_value())
        {
            return std::nullopt;
        }
        action.statusTick = *statusTickValue;
        return action;
    }

    if (argumentCount >= 4)
    {
        const std::optional<std::uint64_t> statusMagnitudeValue =
            ReadOptionalUnsignedArgument<std::uint64_t>(call.arguments, argumentOffset + 1, static_cast<std::uint64_t>(0));
        if (!statusMagnitudeValue.has_value())
        {
            return std::nullopt;
        }
        action.statusMagnitude = *statusMagnitudeValue;
        const std::optional<std::uint32_t> statusTickValue =
            ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, argumentOffset + 2, static_cast<std::uint32_t>(0));
        if (!statusTickValue.has_value())
        {
            return std::nullopt;
        }
        action.statusTick = *statusTickValue;
        const std::optional<std::uint32_t> statusDurationValue =
            ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, argumentOffset + 3, static_cast<std::uint32_t>(0));
        if (!statusDurationValue.has_value())
        {
            return std::nullopt;
        }
        action.statusDuration = *statusDurationValue;
        return action;
    }

    if (argumentCount >= 3)
    {
        const std::optional<std::uint8_t> statusTierValue =
            ReadOptionalUnsignedArgument<std::uint8_t>(call.arguments, argumentOffset + 1, static_cast<std::uint8_t>(0));
        if (!statusTierValue.has_value())
        {
            return std::nullopt;
        }
        action.statusTier = *statusTierValue;
        const std::optional<std::uint64_t> statusMagnitudeValue =
            ReadOptionalUnsignedArgument<std::uint64_t>(call.arguments, argumentOffset + 2, static_cast<std::uint64_t>(0));
        if (!statusMagnitudeValue.has_value())
        {
            return std::nullopt;
        }
        action.statusMagnitude = *statusMagnitudeValue;
        return action;
    }

    if (argumentCount >= 2)
    {
        const std::optional<std::uint8_t> statusTierValue =
            ReadOptionalUnsignedArgument<std::uint8_t>(call.arguments, argumentOffset + 1, static_cast<std::uint8_t>(0));
        if (!statusTierValue.has_value())
        {
            return std::nullopt;
        }
        action.statusTier = *statusTierValue;
    }

    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeStatusEffectRemoveAction(
    const lua::LuaCallbackTableRecordedCall& call,
    std::uint32_t                            characterId)
{
    std::size_t   argumentOffset = 0;
    std::uint32_t actorId        = characterId;
    // The resolver puts another actor's id in front of a removal aimed at it.
    const bool routedOwner = call.arguments.size() >= 2 &&
                             call.arguments.front().type == lua::LuaCallbackArgumentType::ActorId;
    if (routedOwner)
    {
        const std::optional<std::uint32_t> routedActorId =
            ReadActorIdOrNumberArgument(call.arguments, 0);
        if (!routedActorId.has_value())
        {
            return std::nullopt;
        }
        actorId        = *routedActorId;
        argumentOffset = 1;
    }
    std::optional<std::uint32_t> statusEffectId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, argumentOffset);
    if (!statusEffectId.has_value() || actorId == 0)
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind           = MapLuaRuntimeActionKind::StatusEffectRemove;
    action.actorId        = actorId;
    action.statusEffectId = *statusEffectId;
    return action;
}

[[nodiscard]] std::optional<MapLuaRuntimeAction> MakeStatusEffectReplaceAction(
    const lua::LuaCallbackTableRecordedCall& call)
{
    std::optional<std::uint32_t> statusEffectId =
        ReadActorIdOrNumberArgument(call.arguments, 0);
    std::optional<std::uint32_t> replacementStatusEffectId =
        ReadUnsignedNumberArgument<std::uint32_t>(call.arguments, 1);
    if (!statusEffectId.has_value() || !replacementStatusEffectId.has_value())
    {
        return std::nullopt;
    }

    MapLuaRuntimeAction action;
    action.kind                      = MapLuaRuntimeActionKind::StatusEffectReplace;
    action.statusEffectId            = *statusEffectId;
    action.replacementStatusEffectId = *replacementStatusEffectId;
    const std::optional<std::uint8_t> statusTierValue =
        ReadOptionalUnsignedArgument<std::uint8_t>(call.arguments, 2, static_cast<std::uint8_t>(0));
    if (!statusTierValue.has_value())
    {
        return std::nullopt;
    }
    action.statusTier = *statusTierValue;
    const std::optional<std::uint64_t> statusMagnitudeValue =
        ReadOptionalUnsignedArgument<std::uint64_t>(call.arguments, 3, static_cast<std::uint64_t>(0));
    if (!statusMagnitudeValue.has_value())
    {
        return std::nullopt;
    }
    action.statusMagnitude = *statusMagnitudeValue;
    const std::optional<std::uint32_t> statusDurationValue =
        ReadOptionalUnsignedArgument<std::uint32_t>(call.arguments, 4, static_cast<std::uint32_t>(0));
    if (!statusDurationValue.has_value())
    {
        return std::nullopt;
    }
    action.statusDuration = *statusDurationValue;
    return action;
}

std::optional<LuaHandleValue> MapLuaHandleResolver::ResolveStatus(lua::LuaStatusKey key) const
{
    const bool          playerOwner = impl_->context.session.character.has_value() &&
                                      impl_->context.session.character->id == key.ownerActorId;
    const StatusEffect* targetEffect =
        playerOwner ? nullptr : impl_->FindTargetStatus(key.ownerActorId, key.statusEffectId);
    if (!playerOwner && targetEffect == nullptr)
    {
        return std::nullopt;
    }
    const Impl::StatusMembershipOverlay* projected =
        playerOwner ? impl_->ProjectedStatus(key.ownerActorId, key.statusEffectId) : nullptr;
    if (projected != nullptr && !projected->present)
    {
        return std::nullopt;
    }
    const StatusEffect*          effect = targetEffect != nullptr ? targetEffect
                                          : projected == nullptr  ? impl_->context.session.statusEffects.Get(
                                                                        ToEffectId(NormalizeStatusEffectId(key.statusEffectId)))
                                                                  : nullptr;
    const CharacterStatusEffect* row    = nullptr;
    if (playerOwner && projected == nullptr && effect == nullptr)
    {
        const auto found = std::find_if(
            impl_->context.session.character->statusEffects.begin(),
            impl_->context.session.character->statusEffects.end(),
            [key](const CharacterStatusEffect& candidate)
            {
                const std::optional<std::uint16_t> clientId = candidate.ClientStatusId();
                return candidate.statusId == key.statusEffectId ||
                       (clientId.has_value() && *clientId == key.statusEffectId);
            });
        if (found != impl_->context.session.character->statusEffects.end())
        {
            row = &*found;
        }
    }
    if (projected == nullptr && effect == nullptr && row == nullptr)
    {
        return std::nullopt;
    }
    const CharacterStatusEffect           effectRow = effect != nullptr
                                                          ? effect->ToCharacterRow()
                                                          : CharacterStatusEffect{};
    const std::uint32_t                   id        = projected != nullptr
                                                          ? projected->statusEffectId
                                                      : effect != nullptr ? effectRow.statusId
                                                                          : row->statusId;
    const std::uint32_t                   clientId  = projected != nullptr
                                                          ? projected->statusId
                                                      : effect != nullptr
                                                          ? effectRow.ClientStatusId().value_or(0)
                                                          : row->ClientStatusId().value_or(0);
    std::map<std::string, LuaHandleValue> fields    = {
        { "id", static_cast<double>(id) },
        { "statusEffectId", static_cast<double>(id) },
        { "statusId", static_cast<double>(clientId) },
        { "magnitude", static_cast<double>(projected != nullptr ? projected->magnitude : effect != nullptr ? effect->magnitude
                                                                                                           : row->magnitude) },
        { "tier", static_cast<double>(projected != nullptr ? projected->tier : effect != nullptr ? effect->tier
                                                                                                 : row->tier) },
        { "durationMs", static_cast<double>(projected != nullptr ? projected->duration : effect != nullptr ? effect->durationMs
                                                                                                           : row->duration) },
        { "tickIntervalMs", static_cast<double>(projected != nullptr ? projected->tick : effect != nullptr ? effect->tickIntervalMs
                                                                                                           : row->tick) },
        { "tickCount", static_cast<double>(effect != nullptr ? effect->tickCount : 0) },
        { "sourceActorId", static_cast<double>(effect != nullptr ? effect->sourceActorId : 0) },
        { "extra", static_cast<double>(projected != nullptr ? 0 : effect != nullptr ? effect->extra
                                                                                    : row->extra) },
    };
    const auto overlay = impl_->statusOverlays.find(
        impl_->StatusKey(key.ownerActorId, key.statusEffectId));
    const std::uint64_t liveInstanceGeneration = effect != nullptr ? effect->instanceGeneration : 0;
    if (overlay != impl_->statusOverlays.end() &&
        overlay->second.instanceGeneration == liveInstanceGeneration)
    {
        const Impl::StatusOverlay& values = overlay->second;
        if (values.duration.has_value())
        {
            fields["durationMs"] = static_cast<double>(*values.duration);
        }
        if (values.magnitude.has_value())
        {
            fields["magnitude"] = static_cast<double>(*values.magnitude);
        }
        if (values.tier.has_value())
        {
            fields["tier"] = static_cast<double>(*values.tier);
        }
        if (values.extra.has_value())
        {
            fields["extra"] = static_cast<double>(*values.extra);
        }
    }
    for (std::string_view name : { "getStatusEffectId", "getStatusId", "getDuration", "getTickMs", "getMagnitude", "getTier", "getExtra", "getSource", "setDuration", "setMagnitude", "setTier", "setExtra", "refreshTime" })
    {
        fields.emplace(std::string(name), LuaHandleValue::Method(std::string(name)));
    }
    return LuaHandleValue::Table(std::move(fields));
}

std::optional<LuaHandleValue> MapLuaHandleResolver::CallStatusMethod(
    lua::LuaStatusKey               key,
    std::string_view                name,
    std::span<const LuaHandleValue> arguments) const
{
    const std::optional<LuaHandleValue> root  = ResolveStatus(key);
    const LuaHandleTable*               table = root.has_value() ? root->AsTable() : nullptr;
    if (table == nullptr)
    {
        return std::nullopt;
    }
    const auto updateField = [&]() -> std::optional<MapLuaStatusUpdateField>
    {
        if (name == "setDuration")
        {
            return MapLuaStatusUpdateField::Duration;
        }
        if (name == "setMagnitude")
        {
            return MapLuaStatusUpdateField::Magnitude;
        }
        if (name == "setTier")
        {
            return MapLuaStatusUpdateField::Tier;
        }
        if (name == "setExtra")
        {
            return MapLuaStatusUpdateField::Extra;
        }
        if (name == "refreshTime")
        {
            return MapLuaStatusUpdateField::RefreshTime;
        }
        return std::nullopt;
    }();
    if (updateField.has_value())
    {
        const bool refreshTime = *updateField == MapLuaStatusUpdateField::RefreshTime;
        if (arguments.size() != (refreshTime ? 0U : 1U))
        {
            return std::nullopt;
        }
        const std::optional<std::uint64_t> value = refreshTime
                                                       ? std::optional<std::uint64_t>(0)
                                                       : AsHandleUnsigned<std::uint64_t>(arguments.front());
        // The apply drops a value that does not fit the stored width, so reject it here.
        // A duration is seconds and the live effect holds milliseconds.
        if (!value.has_value() ||
            (*updateField == MapLuaStatusUpdateField::Duration &&
             *value > std::numeric_limits<std::uint32_t>::max() / 1000U) ||
            (*updateField == MapLuaStatusUpdateField::Tier &&
             *value > std::numeric_limits<std::uint8_t>::max()))
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> effectId = [&]() -> std::optional<std::uint32_t>
        {
            const auto found = table->fields.find("statusEffectId");
            return found == table->fields.end()
                       ? std::nullopt
                       : AsHandleUnsigned<std::uint32_t>(found->second);
        }();
        if (!effectId.has_value())
        {
            return std::nullopt;
        }
        if (!refreshTime)
        {
            Impl::StatusOverlay& overlay =
                impl_->statusOverlays[impl_->StatusKey(key.ownerActorId, key.statusEffectId)];
            overlay.instanceGeneration = impl_->ExpectedInstanceGeneration(LuaHandleKey::Status(key));
            switch (*updateField)
            {
                case MapLuaStatusUpdateField::Duration:
                    overlay.duration = *value;
                    break;
                case MapLuaStatusUpdateField::Magnitude:
                    overlay.magnitude = *value;
                    break;
                case MapLuaStatusUpdateField::Tier:
                    overlay.tier = *value;
                    break;
                case MapLuaStatusUpdateField::Extra:
                    overlay.extra = *value;
                    break;
                case MapLuaStatusUpdateField::RefreshTime:
                    break;
            }
        }
        const std::uint64_t sequence = impl_->NextSequence();
        const std::uint64_t expectedInstanceGeneration =
            impl_->ExpectedInstanceGeneration(LuaHandleKey::Status(key));
        const std::uint64_t expectedSessionGeneration =
            SessionRegistrationIdentity(impl_->context.session);
        impl_->statusUpdateIntents.push_back(
            { static_cast<std::uint32_t>(key.ownerActorId),
              *effectId,
              *updateField,
              *value,
              sequence,
              expectedInstanceGeneration,
              expectedSessionGeneration,
              expectedInstanceGeneration != 0 });
        impl_->Record(LuaHandleKey::Status(key), name, arguments, sequence);
        return LuaHandleValue();
    }
    const std::map<std::string, std::string> accessors = {
        { "getStatusEffectId", "statusEffectId" },
        { "getStatusId", "statusId" },
        { "getDuration", "durationMs" },
        { "getTickMs", "tickIntervalMs" },
        { "getMagnitude", "magnitude" },
        { "getTier", "tier" },
        { "getExtra", "extra" },
        // Song scripts compare the source against caster.actorId; handles
        // carry no cross-object equality, so the numeric id is the faithful
        // comparison. See scripts/actions/spells/ballad_of_magi.lua.
        { "getSource", "sourceActorId" },
    };
    const auto accessor = accessors.find(std::string(name));
    if (accessor != accessors.end())
    {
        const auto value = table->fields.find(accessor->second);
        return value == table->fields.end() ? std::optional<LuaHandleValue>(LuaHandleValue())
                                            : std::optional<LuaHandleValue>(value->second);
    }
    impl_->Record(LuaHandleKey::Status(key), name, arguments);
    return LuaHandleValue();
}

ArmResult CallEntityScope::CallStatusEffectsReadArm() const
{
    if (name == AppendMethodPath("statusEffects", "getEffects"))
    {
        // A player owner reads its session's container; a current target that
        // is not a player reads the statuses its dispatch snapshot carried.
        const MapSession* owner = isPlayer ? &session
                                  : key.actorId <= std::numeric_limits<std::uint32_t>::max() && impl_->context.sessions != nullptr
                                      ? impl_->context.sessions->FindSessionByCharacterId(static_cast<std::uint32_t>(key.actorId))
                                      : nullptr;
        if (owner != nullptr)
        {
            return makeStatusEffectsArray(owner->statusEffects.Effects());
        }
        if (impl_->context.currentTarget.has_value() && impl_->context.currentTarget->actorId == key.actorId)
        {
            return makeStatusEffectsArray(impl_->context.currentTarget->statusEffects);
        }
        return std::nullopt;
    }

    return {};
}

ArmResult CallEntityScope::CallStatusEffectArms() const
{
    constexpr std::string_view statusEffectsPrefix = "statusEffects\x1f";
    const bool                 nestedStatusMethod =
        (isPlayer || (impl_->context.currentTarget.has_value() &&
                      impl_->context.currentTarget->actorId == key.actorId)) &&
        name.rfind(statusEffectsPrefix, 0) == 0;
    const std::string_view statusMethod = nestedStatusMethod
                                              ? name.substr(statusEffectsPrefix.size())
                                              : name;
    if (nestedStatusMethod &&
        (statusMethod == "hasStatusEffect" || statusMethod == "getStatusEffect"))
    {
        if (arguments.empty())
        {
            return statusMethod == "hasStatusEffect" ? LuaHandleValue(false)
                                                     : LuaHandleValue();
        }
        const std::optional<std::uint32_t> statusEffectId =
            statusEffectIdArgument(arguments.front());
        if (!statusEffectId.has_value() ||
            !impl_->HasProjectedStatus(key.actorId, *statusEffectId))
        {
            return statusMethod == "hasStatusEffect" ? LuaHandleValue(false)
                                                     : LuaHandleValue();
        }
        // A live status past its end stays in the container until the sweep;
        // scripts see it as gone, as the native status checks do. One clock
        // reading per dispatch keeps hasStatusEffect and getStatusEffect agreeing.
        const StatusEffect* live =
            isPlayer && impl_->ProjectedStatus(key.actorId, *statusEffectId) == nullptr
                ? session.statusEffects.Get(ToEffectId(NormalizeStatusEffectId(*statusEffectId)))
                : nullptr;
        if (live != nullptr && live->IsExpired(impl_->statusNowMillis))
        {
            return statusMethod == "hasStatusEffect" ? LuaHandleValue(false)
                                                     : LuaHandleValue();
        }
        if (statusMethod == "hasStatusEffect")
        {
            return LuaHandleValue(true);
        }
        if (arguments.size() > 1)
        {
            const std::optional<std::uint8_t> expectedTier =
                HandleUnsignedOr<std::uint8_t>(arguments[1], 0xffU);
            if (!expectedTier.has_value())
            {
                return std::nullopt;
            }
            if (*expectedTier != 0xffU)
            {
                const std::optional<LuaHandleValue> status = ResolveStatus(
                    { key.actorId, *statusEffectId });
                const LuaHandleTable* table =
                    status.has_value() ? status->AsTable() : nullptr;
                if (table == nullptr)
                {
                    return LuaHandleValue();
                }
                const auto tier = table->fields.find("tier");
                if (tier == table->fields.end() ||
                    AsHandleUnsigned<std::uint8_t>(tier->second) != expectedTier)
                {
                    return LuaHandleValue();
                }
            }
        }
        return LuaHandleValue::Reference(
            LuaHandleKey::Status({ key.actorId, *statusEffectId }));
    }
    if (isPlayer &&
        (statusMethod == "addStatusEffect" || statusMethod == "removeStatusEffect"))
    {
        if (arguments.empty())
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> statusEffectId =
            statusEffectIdArgument(arguments.front());
        if (!statusEffectId.has_value())
        {
            return std::nullopt;
        }
        const std::uint64_t sequence = impl_->NextSequence();
        if (statusMethod == "addStatusEffect")
        {
            if (!impl_->RememberStatusAdded(
                    key.actorId, *statusEffectId, arguments, sequence))
            {
                return std::nullopt;
            }
            impl_->Record(
                LuaHandleKey::Entity(key), statusMethod, arguments, sequence);
        }
        else
        {
            // Capture the removed instance identity before the membership
            // overlay invalidates the handle used by the runtime action.
            impl_->Record(
                LuaHandleKey::Entity(key), statusMethod, arguments, sequence);
            impl_->RememberStatusRemoved(key.actorId, *statusEffectId, sequence);
        }
        return LuaHandleValue();
    }
    if (!isPlayer && (statusMethod == "hasStatusEffect" || statusMethod == "getStatusEffect"))
    {
        // Non-player owners cannot project membership: report absent so
        // song, dispel, and esuna scripts take their nil-guarded branches.
        // Writes still record through the blocks below.
        return statusMethod == "hasStatusEffect" ? LuaHandleValue(false)
                                                 : LuaHandleValue();
    }
    // Flagged-status queries read the live player container, or the dispatch
    // snapshot of a mob target. Other non-player owners report absent; their
    // writes still record.
    if (statusMethod == "hasStatusEffectByFlag" || statusMethod == "getRandomEffectByFlag")
    {
        if (!nestedStatusMethod || arguments.empty())
        {
            return statusMethod == "hasStatusEffectByFlag" ? LuaHandleValue(false)
                                                           : LuaHandleValue();
        }
        const std::optional<std::uint32_t> flagArg = HandleUnsignedOr<std::uint32_t>(arguments[0], 0);
        if (!flagArg.has_value())
        {
            return std::nullopt;
        }
        const std::uint32_t              flag  = *flagArg;
        const StatusEffect*              match = nullptr;
        std::vector<const StatusEffect*> matches;
        const bool                       playerOwned =
            isPlayer || (impl_->context.sessions != nullptr &&
                         key.actorId <= std::numeric_limits<std::uint32_t>::max() &&
                         impl_->context.sessions->FindSessionByCharacterId(
                             static_cast<std::uint32_t>(key.actorId)) != nullptr);
        const std::span<const StatusEffect> candidates =
            isPlayer ? session.statusEffects.Effects()
                     : std::span<const StatusEffect>(impl_->context.currentTarget->statusEffects);
        // An effect past its duration stays listed until status maintenance
        // removes it, but it is no longer dispellable or cleansable.
        const auto nowMillis = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
                                                              std::chrono::system_clock::now().time_since_epoch())
                                                              .count());
        for (const StatusEffect& effect : candidates)
        {
            if (effect.IsExpired(nowMillis))
            {
                continue;
            }
            // A player's own flag word is empty; its flags live in the catalog.
            // This holds for another player's target snapshot as well.
            if (flag != 0 &&
                !(playerOwned ? impl_->context.statusEffectCatalog != nullptr &&
                                    (impl_->context.statusEffectCatalog->FindFlags(
                                         kCharacterStatusEffectIdBase + ToRawEffectId(effect.id)) &
                                     flag) != 0U
                              : effect.HasFlag(flag)))
            {
                continue;
            }
            if (flag == 0 && effect.id == EffectId::None)
            {
                continue;
            }
            const std::uint32_t effectId = static_cast<std::uint32_t>(effect.id);
            if (isPlayer ? !impl_->HasProjectedStatus(key.actorId, effectId)
                         : impl_->FindTargetStatus(key.actorId, effectId) == nullptr)
            {
                continue;
            }
            if (statusMethod == "getRandomEffectByFlag")
            {
                matches.push_back(&effect);
                continue;
            }
            match = &effect;
            break;
        }
        if (!matches.empty())
        {
            static thread_local std::mt19937 generator(std::random_device{}());
            match = matches[std::uniform_int_distribution<std::size_t>(0U, matches.size() - 1U)(generator)];
        }
        if (statusMethod == "hasStatusEffectByFlag")
        {
            return LuaHandleValue(match != nullptr);
        }
        if (match == nullptr)
        {
            return LuaHandleValue();
        }
        return LuaHandleValue::Reference(LuaHandleKey::Status(
            { key.actorId, static_cast<std::uint32_t>(match->id) }));
    }
    if (nestedStatusMethod && statusMethod == "replaceEffect")
    {
        if (arguments.size() < 2)
        {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> statusEffectId =
            statusEffectIdArgument(arguments.front());
        const std::optional<std::uint32_t> replacementId =
            statusEffectIdArgument(arguments[1]);
        if (!statusEffectId.has_value() || !replacementId.has_value())
        {
            return std::nullopt;
        }
        // Record the numeric form so the replace maker reads both ids; the
        // reference form would not survive argument decoding. A status handle
        // carries the runtime id, but the applier matches storage ids.
        std::vector<LuaHandleValue> routed;
        routed.emplace_back(static_cast<double>(PackedStatusEffectId(*statusEffectId)));
        routed.emplace_back(static_cast<double>(*replacementId));
        for (std::size_t index = 2; index < arguments.size(); ++index)
        {
            routed.push_back(arguments[index]);
        }
        const std::uint64_t sequence = impl_->NextSequence();
        impl_->Record(LuaHandleKey::Entity(key), statusMethod, routed, sequence);
        if (isPlayer)
        {
            impl_->RememberStatusRemoved(key.actorId, *statusEffectId, sequence);
        }
        return LuaHandleValue();
    }
    if (!isPlayer &&
        (statusMethod == "addStatusEffect" || statusMethod == "removeStatusEffect"))
    {
        if (arguments.empty())
        {
            return std::nullopt;
        }
        // Non-player owners (mobs, world players) cannot project
        // membership, but their writes still reach the applier keyed by the
        // owner entity. Numbers pass through; status references resolve to
        // their effect id so makers decode them.
        const std::optional<std::uint32_t> statusEffectId =
            statusEffectIdArgument(arguments.front());
        if (!statusEffectId.has_value())
        {
            return std::nullopt;
        }
        std::vector<LuaHandleValue> routed;
        routed.emplace_back(static_cast<double>(*statusEffectId));
        for (std::size_t index = 1; index < arguments.size(); ++index)
        {
            routed.push_back(arguments[index]);
        }
        const std::uint64_t sequence = impl_->NextSequence();
        impl_->Record(LuaHandleKey::Entity(key), statusMethod, routed, sequence);
        if (statusMethod == "removeStatusEffect" && nestedStatusMethod)
        {
            impl_->RememberStatusRemoved(key.actorId, *statusEffectId, sequence);
        }
        return LuaHandleValue();
    }

    return {};
}

} // namespace bahamut::map
