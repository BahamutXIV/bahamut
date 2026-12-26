#include "map_runtime.h"

#include "actor/character_persistence.h"
#include "battle/battle_entity.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "mob/hp_per_mille.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/s2c/0x00d3_set_actor_target_animated.h"
#include "protocol/game/s2c/0x00d6_set_actor_appearance.h"
#include "protocol/game/s2c/0x00d8_set_actor_bg_properties.h"
#include "protocol/game/s2c/0x00d9_play_bg_animation.h"
#include "protocol/game/s2c/0x00da_unknown_0xda.h"
#include "protocol/game/s2c/0x00db_set_actor_target.h"
#include "protocol/game/s2c/0x00e1_unknown_0xe1.h"
#include "protocol/game/s2c/0x00e3_set_actor_quest_graphic.h"
#include "protocol/game/s2c/0x00e4_set_sheathed_weapon_hidden.h"
#include "protocol/game/s2c/0x0130_run_event_function.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/game/s2c/0x013d_set_display_name.h"
#include "protocol/game/s2c/0x0144_set_actor_sub_stat.h"
#include "protocol/game/s2c/0x0145_set_actor_icon.h"
#include "protocol/game/support/lua_params.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AppendEventPacket;
using runtime_detail::kBahamutEmoteAnimationPrefix;
using runtime_detail::kBahamutEmoteControlNoIncrement;

std::uint32_t PlayerNetStatus(const MapSession& session)
{
    std::uint32_t status = protocol::map::kSetActorIconNone;
    if (session.isLinkDead)
    {
        status |= protocol::map::kSetActorIconDisconnecting;
    }
    if (session.character.has_value() && session.character->gmBadge)
    {
        status |= protocol::map::kSetActorIconGm;
    }
    // Server design choice: no capture ties the profile selector to the away bubble.
    if (session.searchProfile.status == protocol::map::kPlayerSearchStatusAfk)
    {
        status |= protocol::map::kSetActorIconAfk;
    }
    return status;
}

bool MapRuntime::ApplyPlayerAwayStatus(
    MapRuntimeResult&              result,
    const MapPacketProcessorEvent& event)
{
    if (event.action != MapSessionAction::PlayerSearchProfileUpdated)
    {
        return true;
    }

    MapSession* session = sessions_.GetSession(event.sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    if (!RefreshAwayStatus(result.clientSends, *session))
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerSetAway(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    // The /away command shares the profile selector that the away bubble follows.
    std::uint16_t& selector = session->searchProfile.status;
    if (action.away)
    {
        selector = protocol::map::kPlayerSearchStatusAfk;
    }
    else if (selector == protocol::map::kPlayerSearchStatusAfk)
    {
        selector = 0;
    }
    if (!RefreshAwayStatus(result.clientSends, *session))
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    return true;
}

bool MapRuntime::RefreshAwayStatus(std::vector<protocol::SubPacket>& sends, MapSession& session)
{
    const std::uint32_t word = PlayerNetStatus(session);
    const bool          away = (word & protocol::map::kSetActorIconAfk) != 0;
    if (away == session.nameplateAway)
    {
        return true;
    }
    session.nameplateAway = away;

    // The client replaces its own word too, so the player's nameplate follows.
    std::optional<protocol::SubPacket> icon =
        protocol::map::BuildSetActorIconPacket(session.ActorId(), word);
    if (!icon.has_value() || !BroadcastPlayerNetStatus(session))
    {
        return false;
    }
    sends.push_back(std::move(*icon));
    return true;
}

bool MapRuntime::BroadcastPlayerNetStatus(const MapSession& session)
{
    if (!session.character.has_value())
    {
        return true;
    }

    std::optional<protocol::SubPacket> icon =
        protocol::map::BuildSetActorIconPacket(session.ActorId(), PlayerNetStatus(session));
    if (!icon.has_value())
    {
        return false;
    }

    BroadcastToZone(
        session.zoneId,
        { std::move(*icon) },
        session.sessionId,
        session.character->position,
        SessionBroadcastScope(session));
    return true;
}

EventRuntimeResult MapRuntime::SetActorQuestGraphic(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::int32_t  graphicNum)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorQuestGraphicPacket(actorId, graphicNum);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::ChangeActorExtraStat(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t iconCode)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorIconPacket(actorId, iconCode);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetDisplayName(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::uint32_t    displayNameId,
    std::string_view customName)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetDisplayNamePacket(actorId, displayNameId, customName);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorAppearance(
    std::uint32_t                  sessionId,
    std::uint32_t                  actorId,
    std::uint32_t                  modelId,
    std::span<const std::uint32_t> appearanceIds)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorAppearancePacket(actorId, modelId, appearanceIds);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorBGProperties(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t value1,
    std::uint32_t value2)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorBGPropertiesPacket(actorId, value1, value2);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorPropertyValues(
    std::uint32_t                                         sessionId,
    std::uint32_t                                         actorId,
    std::string_view                                      targetName,
    std::span<const protocol::map::SetActorPropertyValue> values,
    bool                                                  isMore,
    bool                                                  isArrayMode)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(
            actorId,
            targetName,
            values,
            isMore,
            isArrayMode);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorPropertyBuffer(
    std::uint32_t                 sessionId,
    std::uint32_t                 actorId,
    std::string_view              targetName,
    std::uint32_t                 propertyId,
    std::span<const std::uint8_t> buffer,
    std::uint8_t                  page,
    bool                          isArrayMode)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyBufferPacket(
            actorId,
            targetName,
            propertyId,
            buffer,
            page,
            isArrayMode);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::DoActorEmote(
    std::uint32_t sessionId,
    std::uint32_t sourceActorId,
    std::uint32_t targetedActorId,
    std::uint32_t animationId,
    std::uint32_t descriptionId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (sourceActorId == 0)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    if (targetedActorId == 0)
    {
        targetedActorId = sourceActorId;
        if (descriptionId != kBahamutEmoteControlNoIncrement)
        {
            ++descriptionId;
        }
    }

    const std::uint32_t value =
        kBahamutEmoteAnimationPrefix | (animationId << 12);
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildUnknown0xE1Packet(
            sourceActorId,
            value,
            targetedActorId,
            descriptionId);
    if (!packet.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    if (session->character.has_value())
    {
        BroadcastEmoteToPrivateAreaPeers(sessionId, *session->character, *packet);
    }

    result.clientSends.push_back(std::move(*packet));
    return result;
}

void MapRuntime::BroadcastEmoteToPrivateAreaPeers(
    const std::uint32_t        sourceSessionId,
    const CharacterCore&       sourceCharacter,
    const protocol::SubPacket& packet)
{
    const bool          isPublicZone  = !sourceCharacter.currentPrivateArea.has_value();
    const MapSession*   sourceSession = sessions_.GetSession(sourceSessionId);
    const std::uint64_t sourceContentGroupId =
        sourceSession != nullptr ? PeerContentGroupId(*sourceSession) : 0;

    for (const std::uint32_t peerSessionId : sessions_.SessionIds())
    {
        if (peerSessionId == sourceSessionId)
        {
            continue;
        }

        const MapSession* peerSession = sessions_.GetSession(peerSessionId);
        if (peerSession == nullptr || !peerSession->character.has_value())
        {
            continue;
        }

        if (!peerSession->zoneInComplete || peerSession->updatesLocked)
        {
            continue;
        }

        const CharacterCore& peerCharacter = *peerSession->character;
        // A pair retained across a seamless crossing still shows the emoting actor.
        const bool retained = sourceSession != nullptr && HasRetainedSeamlessPeer(*sourceSession, *peerSession);
        if (!retained && (peerCharacter.currentZoneId != sourceCharacter.currentZoneId ||
                          peerCharacter.currentPrivateArea != sourceCharacter.currentPrivateArea ||
                          peerCharacter.currentPrivateAreaType != sourceCharacter.currentPrivateAreaType))
        {
            continue;
        }

        // Content areas with the same name are distinct instances for each
        // session. Only members of the same instance are peers.
        if (peerCharacter.currentContentInstanceId != sourceCharacter.currentContentInstanceId)
        {
            continue;
        }

        if (sourceContentGroupId != PeerContentGroupId(*peerSession))
        {
            continue;
        }

        if (isPublicZone && !retained && !IsWithinAreaOfInterest(sourceCharacter.position, peerSessionId))
        {
            continue;
        }

        AppendPendingSessionSends(peerSessionId, { packet });
    }
}

EventRuntimeResult MapRuntime::PlayAnimationOnActor(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t animationId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    // The wire meaning remains opaque. Preserve the observed client animation
    // projection behind the gameplay-level operation.
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildUnknown0xDAPacket(actorId, animationId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::PlayBGAnimation(
    std::uint32_t                sessionId,
    std::uint32_t                actorId,
    std::string_view             animationName,
    std::optional<std::uint32_t> offsetSeconds,
    bool                         plainFirst)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (!offsetSeconds.has_value() || plainFirst)
    {
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildPlayBGAnimationPacket(actorId, animationName);
        if (!AppendEventPacket(result, std::move(packet)) || !offsetSeconds.has_value())
        {
            return result;
        }
    }
    if (!session->character.has_value())
    {
        return result;
    }
    // The client scheduler call takes the clip name and its scheduler offset in seconds.
    namespace support = protocol::game::support;
    std::vector<std::uint8_t> params;
    support::AppendLuaString(params, animationName);
    support::AppendLuaInt32(params, static_cast<std::int32_t>(std::min<std::uint32_t>(*offsetSeconds, 3600U)));
    support::AppendLuaEnd(params);
    AppendEventPacket(
        result,
        protocol::map::BuildRunEventFunctionPacket(
            session->character->id, actorId, "noticeEvent", 5, "_runBgSchedulerFromMidstream", params));
    return result;
}

EventRuntimeResult MapRuntime::SetActorTarget(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t targetId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorTargetPacket(actorId, targetId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorTargetAnimated(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t targetId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorTargetAnimatedPacket(actorId, targetId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorState(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t mainState,
    std::uint32_t subState)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorStatePacket(actorId, mainState, subState);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetActorSubStat(
    std::uint32_t               sessionId,
    std::uint32_t               actorId,
    protocol::map::ActorSubStat subStat)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorSubStatPacket(actorId, subStat);
    AppendEventPacket(result, std::move(packet));
    return result;
}

MapBroadcastScope MapRuntime::ActorBroadcastScope(const std::uint32_t actorId) const
{
    if (const AmbientMobSpawn* ambient =
            FindAmbientMobDefinitionByActorId(actorId);
        ambient != nullptr)
    {
        return AmbientMobBroadcastScope(*ambient);
    }

    const MobState* mob = mobs_.Get(actorId);
    if (mob == nullptr || mob->owningSessionId == 0)
    {
        return MapBroadcastScope{};
    }

    if (const MapSession* owner = sessions_.GetSession(mob->owningSessionId);
        owner != nullptr)
    {
        // A finished instance owns nothing a client should still be told about,
        // matching FindContentAreaOwnerSessionId on the same row.
        if (const MapContentAreaState* area =
                FindContentArea(*owner, mob->owningContentAreaId);
            area != nullptr && !area->isFinished)
        {
            return ContentBroadcastScope(*area, owner->currentContentGroupId);
        }
    }

    // No live instance backs this row. Every receiver either stands in a
    // private area, which this unset name cannot equal, or stands in public
    // with instance id zero, so the row's output is dropped rather than leaked.
    return MapBroadcastScope{ std::nullopt,
                              0,
                              (static_cast<std::uint64_t>(mob->owningSessionId) << 32) |
                                  mob->owningContentAreaId,
                              std::nullopt };
}

bool MapRuntime::AppendActorStateAtQuicklyForAll(
    std::vector<protocol::SubPacket>& sends,
    const std::uint32_t               actorId)
{
    if (const MobState* mob = mobs_.Get(actorId); mob != nullptr && mob->retailKo && mob->IsKO())
    {
        // Retail's KO update carries only HP 0 and TP [RCAP ifrit_fight 7761].
        const std::array<protocol::map::SetActorPropertyValue, 2> values = {
            protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.parameterSave.hp[0]"), 0U),
            protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.parameterTemp.tp"), mob->tp),
        };
        std::optional<protocol::SubPacket> packet =
            protocol::map::BuildSetActorPropertyValuesPacket(actorId, "charaWork/stateAtQuicklyForAll", values);
        if (!packet.has_value())
        {
            return false;
        }
        sends.push_back(std::move(*packet));
        return true;
    }
    if (const MobState* mob = mobs_.Get(actorId); mob != nullptr)
    {
        return AppendCharaStateAtQuicklyForAll(
            sends,
            actorId,
            mob->hpPerMille ? HpPerMille(mob->Hp(), mob->HpMax()) : static_cast<std::uint16_t>(mob->Hp()),
            mob->hpPerMille ? kHpPerMilleMax : static_cast<std::uint16_t>(mob->HpMax()),
            static_cast<std::uint16_t>(mob->mp),
            static_cast<std::uint16_t>(mob->mpMax),
            mob->tp);
    }

    if (const MapSession* targetSession = sessions_.FindSessionByCharacterId(actorId);
        targetSession != nullptr && targetSession->character.has_value())
    {
        const CharacterParameters& params = targetSession->character->parameters;
        return AppendCharaStateAtQuicklyForAll(
            sends, actorId, params.hp, params.hpMax, params.mp, params.mpMax, params.tp);
    }

    return false;
}

bool MapRuntime::ApplyLuaActorChangeState(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorId == 0 || action.actorState > std::numeric_limits<std::uint16_t>::max())
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action ActorChangeState");
        return false;
    }

    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr)
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action ActorChangeState");
        return false;
    }

    MapContentActorState* contentActor = FindContentActor(*session, action.actorId);
    if (contentActor == nullptr)
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action ActorChangeState");
        return false;
    }

    contentActor->actorState = static_cast<std::uint16_t>(action.actorState);
    // A spawned actor shows the change at once: retail wakes Ifrit's helpers with
    // 0x0134 state 2 at the pull (ifrit_fight.xiv t=13).
    if (mobs_.Get(action.actorId) != nullptr)
    {
        std::optional<protocol::SubPacket> statePacket =
            protocol::map::BuildSetActorStatePacket(
                action.actorId,
                static_cast<std::uint16_t>(action.actorState),
                protocol::map::kSetActorSubStateMonster);
        if (statePacket.has_value())
        {
            result.clientSends.push_back(std::move(*statePacket));
        }
    }

    // A scripted pacify must actually stop the swings: dropping the enmity
    // table lets the next mob tick fall out of Engaged and emit the
    // passive state trio (man0u101 pacifies the gladiator for the
    // post-match cutscene).
    if (action.actorState == protocol::map::kSetActorStatePassive &&
        mobs_.Get(action.actorId) != nullptr)
    {
        mobs_.GetOrCreate(action.actorId).enmity.Reset();

        // A player still swinging at the pacified actor would re-seed its
        // enmity through DamageMob on the very next tick. Sheathe the
        // owner in the same batch so the pacify holds.
        if (session->attackTarget == action.actorId)
        {
            EventRuntimeResult disengage = DisengagePlayer(status.sessionId);
            if (disengage.Succeeded())
            {
                for (protocol::SubPacket& packet : disengage.clientSends)
                {
                    result.clientSends.push_back(std::move(packet));
                }
            }
            session->currentTarget       = kInvalidActorId;
            session->attackTarget        = protocol::map::kSetTargetNoAttackTarget;
            session->isAutoAttackEnabled = false;
        }
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerGraphicChange(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.FindSessionByCharacterId(action.actorId);
    if (session == nullptr || !session->character.has_value() || action.appearanceSlot >= kCharacterAppearanceIdCount)
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action PlayerGraphicChange");
        return false;
    }

    session->character->appearance.appearanceIds[action.appearanceSlot] = action.appearanceValue;
    return true;
}

bool MapRuntime::ApplyLuaPlayerSendAppearance(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    static_cast<void>(action);
    MapSession* session = sessions_.FindSessionByCharacterId(action.actorId);
    if (session == nullptr || !session->character.has_value())
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action PlayerSendAppearance");
        return false;
    }

    const CharacterCore&               character = *session->character;
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorAppearancePacket(
            character.id,
            character.appearance.modelId,
            character.ShownAppearanceIds());
    if (!packet.has_value())
    {
        SetLuaActionFailure(
            result,
            status,
            "failed to apply Lua runtime action PlayerSendAppearance");
        return false;
    }

    result.clientSends.push_back(*packet);
    BroadcastToZone(
        character.EffectiveZoneId(),
        { std::move(*packet) },
        session->sessionId,
        character.position,
        SessionBroadcastScope(*session));
    return true;
}

bool MapRuntime::ApplyLuaPlayerSetGearHidden(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* session = sessions_.GetSession(status.sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        result.error = MapRuntimeError::MissingSession;
        return false;
    }

    CharacterCore& character = *session->character;
    const bool     isHead    = action.gearSlot == kEquipSlotHead;
    const bool     current   = isHead ? character.headHidden : character.mainHandHidden;
    if (current == action.gearHidden)
    {
        return true;
    }

    const bool headHidden     = isHead ? action.gearHidden : character.headHidden;
    const bool mainHandHidden = isHead ? character.mainHandHidden : action.gearHidden;
    if (!SaveGearVisibility(character.id, headHidden, mainHandHidden).Succeeded())
    {
        result.error                    = MapRuntimeError::CharacterSaveFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return false;
    }
    character.headHidden     = headHidden;
    character.mainHandHidden = mainHandHidden;

    if (isHead)
    {
        MapLuaRuntimeAction appearanceAction;
        appearanceAction.kind    = MapLuaRuntimeActionKind::PlayerSendAppearance;
        appearanceAction.actorId = character.id;
        return ApplyLuaPlayerSendAppearance(result, status, appearanceAction);
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetSheathedWeaponHiddenPacket(character.id, mainHandHidden);
    if (!packet.has_value())
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    result.clientSends.push_back(*packet);
    BroadcastToZone(
        character.EffectiveZoneId(),
        { std::move(*packet) },
        session->sessionId,
        character.position,
        SessionBroadcastScope(*session));
    return true;
}

bool MapRuntime::ApplyLuaWorldManagerSetActorState(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.actorState > std::numeric_limits<std::uint16_t>::max() ||
        action.actorSubState > std::numeric_limits<std::uint16_t>::max())
    {
        SetLuaActionFailure(result, status, "WorldManagerSetActorState");
        return false;
    }
    for (ScriptActorSpawnDefinition& actor : gmActorSpawn_)
    {
        if (actor.actorId == action.actorId)
        {
            actor.actorState = static_cast<std::uint16_t>(action.actorState);
            break;
        }
    }
    for (ScriptActorSpawnDefinition& actor : forcedInstanceActorSpawn_)
    {
        if (actor.actorId == action.actorId)
        {
            actor.actorState = static_cast<std::uint16_t>(action.actorState);
            break;
        }
    }
    return AppendLuaActionResult(
        result,
        status,
        SetActorState(
            status.sessionId,
            action.actorId,
            action.actorState,
            action.actorSubState),
        "WorldManagerSetActorState");
}

bool MapRuntime::ApplyLuaPlayerDoEmote(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    return AppendLuaActionResult(
        result,
        status,
        DoActorEmote(
            status.sessionId,
            status.characterId,
            action.targetActorId,
            action.animationId,
            action.descriptionId),
        "doEmote");
}

bool MapRuntime::ApplyLuaPlayerChangeMusic(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (action.resetMusic)
    {
        EventRuntimeResult reset;
        MapSession*        session = ResolveEventTargetSession(sessions_, status.sessionId, status.characterId, reset);
        if (session != nullptr)
        {
            // Scripts reset music before the mount state clears, so the mount tier is skipped.
            reset = SetMusic(status.sessionId, status.characterId, CurrentContextMusic(*session, session->zoneId, false), action.musicTrackMode);
            if (reset.Succeeded())
            {
                session->personalMusic.reset();
            }
        }
        return AppendLuaActionResult(result, status, reset, "ResetMusic");
    }
    return AppendLuaActionResult(
        result,
        status,
        SetMusic(
            status.sessionId,
            status.characterId,
            action.musicId,
            action.musicTrackMode),
        "ChangeMusic");
}

} // namespace bahamut::map
