#include "lua_runtime.h"

#include "mob/mob_behavior.h"
#include "protocol/game/support/lua_params.h"
#include "session_lifecycle.h"

#include <bit>
#include <string>
#include <utility>

namespace bahamut::map
{
namespace
{

// Wire type widths are canonical in protocol/game/support/lua_params.h.
using protocol::game::support::LUA_PARAM_ACTOR;
using protocol::game::support::LUA_PARAM_BYTE;
using protocol::game::support::LUA_PARAM_FALSE;
using protocol::game::support::LUA_PARAM_FLOAT;
using protocol::game::support::LUA_PARAM_INT32;
using protocol::game::support::LUA_PARAM_ITEM_OFFER;
using protocol::game::support::LUA_PARAM_ITEM_REF;
using protocol::game::support::LUA_PARAM_NIL;
using protocol::game::support::LUA_PARAM_SHORT;
using protocol::game::support::LUA_PARAM_STRING;
using protocol::game::support::LUA_PARAM_TRUE;
using protocol::game::support::LUA_PARAM_TYPE9;

[[nodiscard]] std::uint16_t readLittleEndianUInt16(std::span<const std::uint8_t> bytes)
{
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(bytes[0]) | (static_cast<std::uint16_t>(bytes[1]) << 8));
}

[[nodiscard]] std::uint32_t readBigEndianUInt32(std::span<const std::uint8_t> bytes)
{
    return (static_cast<std::uint32_t>(bytes[0]) << 24) | (static_cast<std::uint32_t>(bytes[1]) << 16) | (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
}

[[nodiscard]] std::uint64_t readBigEndianUInt64(std::span<const std::uint8_t> bytes)
{
    return (static_cast<std::uint64_t>(bytes[0]) << 56) | (static_cast<std::uint64_t>(bytes[1]) << 48) | (static_cast<std::uint64_t>(bytes[2]) << 40) | (static_cast<std::uint64_t>(bytes[3]) << 32) | (static_cast<std::uint64_t>(bytes[4]) << 24) | (static_cast<std::uint64_t>(bytes[5]) << 16) | (static_cast<std::uint64_t>(bytes[6]) << 8) | static_cast<std::uint64_t>(bytes[7]);
}

[[nodiscard]] bool hasBytes(
    std::span<const std::uint8_t> bytes,
    std::size_t                   offset,
    std::size_t                   count)
{
    return offset <= bytes.size() && count <= bytes.size() - offset;
}

} // namespace

bool MapLuaRuntimeStatus::Succeeded() const
{
    return error == MapLuaRuntimeError::None;
}

bool MapLuaRuntimeParamDecodeResult::Succeeded() const
{
    return error == MapLuaRuntimeParamDecodeError::None;
}

const QuestEnpcRegistry* IMapLuaRuntime::QuestEnpcs() const
{
    return nullptr;
}

std::uint64_t IMapLuaRuntime::CompanyShopActorSource(
    const MapSession& /*session*/,
    std::uint32_t /*eventOwner*/) const
{
    return 0;
}

std::uint32_t IMapLuaRuntime::FindWorldScriptActorId(
    std::uint32_t /*zoneId*/,
    std::string_view /*uniqueId*/,
    std::string_view /*privateAreaName*/,
    std::uint32_t /*privateAreaType*/) const
{
    return 0;
}

std::vector<std::uint32_t> IMapLuaRuntime::FindStreamedScriptActorIds(
    std::span<const std::uint32_t> /*streamedActorIds*/,
    std::string_view /*uniqueId*/,
    std::string_view /*privateAreaName*/,
    std::uint32_t /*privateAreaType*/) const
{
    return {};
}

MapLuaRuntimeStatus IMapLuaRuntime::CallEventStartedHook(
    MapSession&      session,
    std::uint32_t    zoneId,
    std::string_view zoneName)
{
    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Event;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onEventStarted";
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::CallEventUpdateHook(
    MapSession&                                  session,
    std::uint32_t                                zoneId,
    std::string_view                             zoneName,
    std::span<const MapLuaRuntimeActionArgument> arguments)
{
    static_cast<void>(arguments);

    MapLuaRuntimeStatus status;
    status.error        = MapLuaRuntimeError::HookFailed;
    status.hook         = MapLuaHookKind::Event;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onEventUpdate";
    status.executed     = false;
    status.message      = "Lua event update hook is not supported by this runtime";
    return status;
}

void IMapLuaRuntime::SetPlayersInWorld(std::vector<MapLuaPlayerInWorldEntry> /*players*/)
{
}

void IMapLuaRuntime::SetCraftInventoryBatchHandler(
    MapLuaCraftInventoryBatchHandler /*handler*/)
{
}

void IMapLuaRuntime::SetSynthesisSessionHandler(MapLuaSynthesisSessionHandler /*handler*/)
{
}

void IMapLuaRuntime::SetResourceMedicineHandler(MapLuaResourceMedicineHandler /*handler*/)
{
}

void IMapLuaRuntime::SetMateriaConversionHandler(MapLuaMateriaConversionHandler /*handler*/)
{
}

void IMapLuaRuntime::SetMateriaMeldHandler(MapLuaMateriaMeldHandler /*handler*/)
{
}

void IMapLuaRuntime::SetArmoireHandler(MapLuaArmoireHandler /*handler*/)
{
}

void IMapLuaRuntime::SetBazaarPurchaseHandler(MapLuaBazaarPurchaseHandler /*handler*/)
{
}

void IMapLuaRuntime::SetAirshipHandler(MapLuaAirshipHandler /*handler*/)
{
}

void IMapLuaRuntime::SetDolMethodHandler(MapLuaDolMethodHandler /*handler*/)
{
}

void IMapLuaRuntime::SetGuildleveRewardHandler(MapLuaGuildleveRewardHandler /*handler*/)
{
}

void IMapLuaRuntime::SetBehestHandler(MapLuaBehestHandler /*handler*/)
{
}

void IMapLuaRuntime::SetGuildleveInteractionHandler(MapLuaGuildleveInteractionHandler /*handler*/)
{
}

std::shared_ptr<const GatheringCatalog> IMapLuaRuntime::GetGatheringCatalog() const
{
    return {};
}

std::shared_ptr<const FishingCatalog> IMapLuaRuntime::GetFishingCatalog() const
{
    return {};
}

std::shared_ptr<const AirshipCatalog> IMapLuaRuntime::GetAirshipCatalog() const
{
    return {};
}

std::shared_ptr<const FerryCatalog> IMapLuaRuntime::GetFerryCatalog() const
{
    return {};
}

std::shared_ptr<const ApproachDoorCatalog> IMapLuaRuntime::GetApproachDoorCatalog() const
{
    return {};
}

std::shared_ptr<const MobBehaviorCatalog> IMapLuaRuntime::GetMobBehaviorCatalog() const
{
    return EmptyMobBehaviorCatalog();
}

std::span<const MapLuaGatheringPointActorBinding>
IMapLuaRuntime::GatheringPointActorBindings() const
{
    return {};
}

MapLuaRuntimeStatus IMapLuaRuntime::RefreshQuestEnpcs(MapSession& session)
{
    MapLuaRuntimeStatus status;
    status.hook        = MapLuaHookKind::Quest;
    status.sessionId   = session.sessionId;
    status.characterId = session.character.has_value() ? session.character->id : 0;
    status.executed    = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::CallActorSpawnHooks(
    MapSession&                    session,
    std::uint32_t                  zoneId,
    std::string_view               zoneName,
    std::span<const std::uint32_t> actorIds)
{
    static_cast<void>(actorIds);

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Actor;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onSpawn";
    status.executed     = false;
    return status;
}

void IMapLuaRuntime::SettleDeferredCommands(MapSession& /*session*/, bool /*actionsApplied*/)
{
}

MapLuaRuntimeStatus IMapLuaRuntime::CallContentHook(
    const MapSession& session,
    std::uint32_t     zoneId,
    std::string_view  zoneName,
    std::uint32_t     contentAreaId,
    std::string_view  functionName)
{
    (void)contentAreaId;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Content;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = std::string(functionName);
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::CallDirectorHook(
    const MapSession& session,
    std::uint32_t     zoneId,
    std::string_view  zoneName,
    std::uint32_t     directorActorId,
    std::string_view  functionName,
    bool              optional)
{
    (void)directorActorId;
    (void)optional;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Director;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = std::string(functionName);
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::CallQuestHookById(
    MapSession&      session,
    std::uint32_t    zoneId,
    std::string_view zoneName,
    std::uint32_t    questId,
    std::string_view functionName,
    bool             optional,
    bool             settled)
{
    (void)questId;
    (void)optional;
    (void)settled;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Quest;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = std::string(functionName);
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::CallQuestKillHookById(
    MapSession&      session,
    std::uint32_t    zoneId,
    std::string_view zoneName,
    std::uint32_t    questId,
    std::uint32_t    bnpcClassId)
{
    (void)questId;
    (void)bnpcClassId;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Quest;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onKillBNpc";
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::ResumeEventCoroutine(
    MapSession&                                  session,
    std::uint32_t                                zoneId,
    std::string_view                             zoneName,
    std::uint64_t                                coroutineId,
    std::span<const MapLuaRuntimeActionArgument> arguments)
{
    (void)coroutineId;
    (void)arguments;

    MapLuaRuntimeStatus status;
    status.error       = MapLuaRuntimeError::HookFailed;
    status.hook        = MapLuaHookKind::Event;
    status.sessionId   = session.sessionId;
    status.characterId = session.character.has_value() ? session.character->id : 0;
    status.zoneId      = zoneId;
    status.zoneName    = std::string(zoneName);
    status.executed    = false;
    status.message     = "Lua event coroutine resume is not supported by this runtime";
    return status;
}

void IMapLuaRuntime::ReleaseCoroutine(std::uint64_t coroutineId)
{
    (void)coroutineId;
}

MapLuaRuntimeStatus IMapLuaRuntime::ReloadScriptFile(std::string_view scriptPath)
{
    MapLuaRuntimeStatus status;
    status.hook       = MapLuaHookKind::GmCommand;
    status.scriptPath = std::string(scriptPath);
    status.executed   = false;
    status.error      = MapLuaRuntimeError::HookFailed;
    status.message    = "Lua runtime does not support explicit reload";
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::FireEffectTick(
    const MapSession&   session,
    std::uint32_t       zoneId,
    std::string_view    zoneName,
    const StatusEffect& effect)
{
    (void)effect;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Effect;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onEffectTick";
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::FireEffectTick(
    const MobState&     mob,
    std::uint32_t       zoneId,
    std::string_view    zoneName,
    const StatusEffect& effect)
{
    (void)effect;
    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Effect;
    status.executed     = false;
    status.sessionId    = mob.owningSessionId;
    status.characterId  = mob.actorId;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onEffectTick";
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::FireEffectLose(
    const MapSession&   session,
    std::uint32_t       zoneId,
    std::string_view    zoneName,
    const StatusEffect& effect)
{
    (void)effect;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Effect;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onEffectLose";
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::FireEffectHook(
    const MapSession&   session,
    std::uint32_t       zoneId,
    std::string_view    zoneName,
    const StatusEffect& effect,
    std::string_view    hookName)
{
    (void)effect;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Effect;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = std::string(hookName);
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::FireGatheringAction(
    const MapSession& session, std::uint32_t zoneId, std::string_view zoneName, const GatheringAction& action)
{
    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::GatheringAction;
    status.executed     = false;
    status.sessionId    = session.sessionId;
    status.zoneId       = zoneId;
    status.zoneName     = zoneName;
    status.scriptPath   = action.scriptName;
    status.functionName = "onGatheringAction";
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::FireBattleCommand(
    const MapSession&                 session,
    std::uint32_t                     zoneId,
    std::string_view                  zoneName,
    const BattleCommandRequest&       request,
    const BattleCommandDispatchStats& dispatchStats)
{
    (void)request;
    (void)dispatchStats;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::BattleCommand;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onBattleCommand";
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::FireMobBattleCommand(
    const MobState&                   mob,
    std::uint32_t                     zoneId,
    std::string_view                  zoneName,
    const BattleCommandRequest&       request,
    const BattleCommandDispatchStats& dispatchStats)
{
    (void)request;
    (void)dispatchStats;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::BattleCommand;
    status.sessionId    = 0;
    status.characterId  = mob.actorId;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onMobBattleCommand";
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::FireUpdate(
    const std::uint32_t      actorId,
    const std::uint32_t      classId,
    const std::uint32_t      zoneId,
    std::string_view         zoneName,
    std::string_view         scriptPath,
    const CharacterPosition& position,
    const double             elapsedSeconds)
{
    (void)classId;
    (void)scriptPath;
    (void)position;
    (void)elapsedSeconds;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::Update;
    status.sessionId    = 0;
    status.characterId  = actorId;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.functionName = "onUpdate";
    status.executed     = false;
    return status;
}

MapLuaRuntimeStatus IMapLuaRuntime::CallGmCommand(
    MapSession&                                    session,
    std::uint32_t                                  zoneId,
    std::string_view                               zoneName,
    std::string_view                               scriptPath,
    std::span<const GmCommandArg>                  args,
    const std::optional<MapLuaCurrentTargetEntry>& currentTarget)
{
    (void)args;
    (void)currentTarget;

    MapLuaRuntimeStatus status;
    status.hook         = MapLuaHookKind::GmCommand;
    status.sessionId    = session.sessionId;
    status.characterId  = session.character.has_value() ? session.character->id : 0;
    status.zoneId       = zoneId;
    status.zoneName     = std::string(zoneName);
    status.scriptPath   = std::string(scriptPath);
    status.functionName = "onTrigger";
    status.executed     = false;
    return status;
}

std::uint32_t CommandTargetId(const MapSession& session)
{
    const auto decoded = DecodeLuaParams(session.currentEventLuaParams);
    if (decoded.Succeeded() && decoded.arguments.size() > 4U)
    {
        const auto& target = decoded.arguments[4];
        if (target.type == MapLuaRuntimeActionArgumentType::ActorId && target.actorId != 0U && target.actorId != kInvalidActorId)
        {
            return target.actorId;
        }
    }
    return session.currentTarget;
}

MapLuaRuntimeParamDecodeResult DecodeLuaParams(
    std::span<const std::uint8_t> encodedLuaParams)
{
    MapLuaRuntimeParamDecodeResult result;
    std::size_t                    offset = 0;
    while (offset < encodedLuaParams.size())
    {
        const std::uint8_t type = encodedLuaParams[offset];
        ++offset;
        if (type == protocol::game::support::LUA_PARAM_END)
        {
            result.bytesRead = offset;
            return result;
        }

        MapLuaRuntimeActionArgument argument;
        bool                        appendSyntheticNil = false;
        switch (type)
        {
            case LUA_PARAM_INT32:
            {
                if (!hasBytes(encodedLuaParams, offset, 4))
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type        = MapLuaRuntimeActionArgumentType::Number;
                argument.numberValue = static_cast<double>(
                    static_cast<std::int32_t>(
                        readBigEndianUInt32(encodedLuaParams.subspan(offset, 4))));
                offset += 4;
                break;
            }
            case LUA_PARAM_FLOAT:
            {
                if (!hasBytes(encodedLuaParams, offset, 4))
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type        = MapLuaRuntimeActionArgumentType::Number;
                argument.numberValue = static_cast<double>(
                    std::bit_cast<float>(readBigEndianUInt32(encodedLuaParams.subspan(offset, 4))));
                offset += 4;
                break;
            }
            case LUA_PARAM_STRING:
            {
                std::size_t end = offset;
                while (end < encodedLuaParams.size() && encodedLuaParams[end] != 0)
                {
                    ++end;
                }

                if (end == encodedLuaParams.size())
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type = MapLuaRuntimeActionArgumentType::String;
                argument.stringValue.assign(
                    reinterpret_cast<const char*>(encodedLuaParams.data() + offset),
                    end - offset);
                offset = end + 1;
                break;
            }
            case LUA_PARAM_TRUE:
                argument.type      = MapLuaRuntimeActionArgumentType::Boolean;
                argument.boolValue = true;
                break;
            case LUA_PARAM_FALSE:
                argument.type      = MapLuaRuntimeActionArgumentType::Boolean;
                argument.boolValue = false;
                break;
            case LUA_PARAM_NIL:
                argument.type = MapLuaRuntimeActionArgumentType::Nil;
                break;
            case LUA_PARAM_ACTOR:
            {
                if (!hasBytes(encodedLuaParams, offset, 4))
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type    = MapLuaRuntimeActionArgumentType::ActorId;
                argument.actorId = readBigEndianUInt32(encodedLuaParams.subspan(offset, 4));
                offset += 4;
                break;
            }
            case LUA_PARAM_ITEM_REF:
            {
                if (!hasBytes(encodedLuaParams, offset, 7))
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type    = MapLuaRuntimeActionArgumentType::ItemRef;
                argument.actorId = readBigEndianUInt32(encodedLuaParams.subspan(offset, 4));
                offset += 4;
                argument.itemRefUnknown = encodedLuaParams[offset];
                ++offset;
                argument.itemRefSlot = encodedLuaParams[offset];
                ++offset;
                argument.itemRefPackageId = encodedLuaParams[offset];
                ++offset;
                break;
            }
            case LUA_PARAM_ITEM_OFFER:
            {
                const auto list = protocol::game::support::DecodeLuaItemReferenceList(
                    encodedLuaParams.subspan(offset));
                if (!list.has_value())
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type            = MapLuaRuntimeActionArgumentType::ItemOffer;
                argument.actorId         = list->actorId;
                argument.offerReferences = list->references;
                argument.offerSlot       = list->references[0].slot;
                argument.offerPackageId  = list->references[0].packageId;
                argument.offerUnknown1   = static_cast<std::uint8_t>(list->references.size());
                argument.seekSlot        = list->references[1].slot;
                argument.seekPackageId   = list->references[1].packageId;
                argument.seekUnknown2    = static_cast<std::uint8_t>(list->encodedSize);
                offset += list->encodedSize - 1U;
                appendSyntheticNil = true;
                break;
            }
            case LUA_PARAM_TYPE9:
            {
                if (!hasBytes(encodedLuaParams, offset, 16))
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type       = MapLuaRuntimeActionArgumentType::Type9;
                argument.type9Item1 = readBigEndianUInt64(encodedLuaParams.subspan(offset, 8));
                offset += 8;
                argument.type9Item2 = readBigEndianUInt64(encodedLuaParams.subspan(offset, 8));
                offset += 8;
                break;
            }
            case LUA_PARAM_BYTE:
                if (!hasBytes(encodedLuaParams, offset, 1))
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type        = MapLuaRuntimeActionArgumentType::Number;
                argument.numberValue = static_cast<double>(encodedLuaParams[offset]);
                ++offset;
                break;
            case LUA_PARAM_SHORT:
                if (!hasBytes(encodedLuaParams, offset, 2))
                {
                    result.error     = MapLuaRuntimeParamDecodeError::Incomplete;
                    result.bytesRead = offset;
                    return result;
                }

                argument.type        = MapLuaRuntimeActionArgumentType::Number;
                argument.numberValue = static_cast<double>(
                    readLittleEndianUInt16(encodedLuaParams.subspan(offset, 2)));
                offset += 2;
                break;
            default:
                result.error     = MapLuaRuntimeParamDecodeError::UnsupportedType;
                result.bytesRead = offset - 1;
                return result;
        }

        result.arguments.push_back(std::move(argument));
        if (appendSyntheticNil)
        {
            result.arguments.push_back(MapLuaRuntimeActionArgument{});
        }
    }

    result.error     = MapLuaRuntimeParamDecodeError::MissingTerminator;
    result.bytesRead = offset;
    return result;
}

} // namespace bahamut::map
