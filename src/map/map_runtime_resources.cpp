#include "map_runtime.h"

#include "actor/attribute_medicine.h"
#include "actor/player_init.h"
#include "ai/helpers/target_find.h"
#include "battle/battle_entity.h"
#include "battle/combat_status.h"
#include "battle/combo_presentation.h"
#include "battle/level_delta.h"
#include "battle/retaliation.h"
#include "battle/spell_interruption.h"
#include "battle/tp_gain.h"
#include "data/enums/command.h"
#include "data/enums/modifier.h"
#include "data/enums/status_effect.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "map_runtime_inventory.h"
#include "map_runtime_movement.h"
#include "map_settings.h"
#include "parameter_data.h"
#include "protocol/game/c2s/0x0003_chat.h"
#include "protocol/game/c2s/0x00cd_set_target.h"
#include "protocol/game/s2c/0x00da_unknown_0xda.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x013c_command_result_x00.h"
#include "protocol/game/s2c/0x0145_set_actor_icon.h"
#include "protocol/game/s2c/0x0179_set_actor_status_all.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AppendWeaponStateFlushCompanions;
using runtime_detail::ApplyDamageOutcome;
using runtime_detail::ApplyDamageTo;
using runtime_detail::ApplyRevivalGearWear;
using runtime_detail::GetRawActorModifier;
using runtime_detail::HasUnspentBonusPoints;
using runtime_detail::kInCombatRecoveryRamp;
using runtime_detail::kOutOfCombatRecoveryRamp;
using runtime_detail::kOutOfCombatTpDecayPerTick;
using runtime_detail::kPlayerDeathTimerMs;
using runtime_detail::kStatusLossAnimationId;
using runtime_detail::kTpCap;
using runtime_detail::kTpThresholdSignalValue;
using runtime_detail::PlayerHasMobEnmity;
using runtime_detail::RollCounterChance;
using runtime_detail::ShouldRetaliate;

// worldMaster 30109 "regains consciousness" for an in-place raise, with the HP restored. INFERRED
// for spells and items: the captured row followed a won duty
// (xivl-captures:studies/battle-result-backfit/derived/battle-result-rows.csv).
static std::optional<protocol::SubPacket> BuildRegainedConsciousnessRow(const std::uint32_t actorId, const std::uint32_t hp)
{
    protocol::map::CommandResult row;
    row.targetId          = actorId;
    row.amount            = static_cast<std::uint16_t>(std::min<std::uint32_t>(hp, std::numeric_limits<std::uint16_t>::max()));
    row.worldMasterTextId = 30109;
    row.effectId          = 0x30100102U;
    row.param             = 1;
    row.hitNum            = 1;
    // The message animation: the raise animation is sent on its own.
    return protocol::map::BuildCommandResultX01Packet(actorId, 0x7C000062U, 0U, row);
}

[[nodiscard]] std::int32_t GetActorModifier(
    const MapSession& session,
    std::uint32_t     actorId,
    std::uint32_t     modifierId)
{
    return GetRawActorModifier(session, actorId, modifierId);
}

// The sheet shows base plus status modifiers; stored parameters stay base so combat does not count them twice.
static std::uint16_t SheetRating(const std::uint16_t base, const std::int32_t modifier)
{
    return static_cast<std::uint16_t>(std::clamp<std::int64_t>(
        static_cast<std::int64_t>(base) + modifier, 0, std::numeric_limits<std::uint16_t>::max()));
}

std::uint16_t SheetAttackRating(const MapSession& session)
{
    const std::uint32_t actorId = session.character->id;
    return SheetRating(
        session.character->parameters.attack,
        GetActorModifier(session, actorId, kAttackModifierId) +
            PlayerAttributeMedicineModifier(*session.character, kAttackModifierId, CurrentMillisecondsUtc()) +
            BerserkAttackModifier(session.statusEffects));
}

std::uint16_t SheetDefenseRating(const MapSession& session)
{
    return SheetRating(
        session.character->parameters.defense,
        GetActorModifier(session, session.character->id, kDefenseModifierId) + BerserkDefenseModifier(session.statusEffects));
}

namespace runtime_detail
{

bool PlayerHasMobEnmity(const MapSession& session, const MobRegistry& mobs)
{
    for (const std::uint32_t mobId : mobs.MobIds())
    {
        const MobState* mob = mobs.Get(mobId);
        if (mob != nullptr && mob->zoneId == session.zoneId &&
            mob->enmity.EnmityForEntity(session.character->id).has_value())
        {
            return true;
        }
    }
    return false;
}

} // namespace runtime_detail

EventRuntimeResult MapRuntime::SetActorHp(
    std::uint32_t sessionId,
    std::uint32_t hpValue)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    // Write through the session sink so the MinimumHpLock floor and the
    // hpMax ceiling both apply to scripted values.
    const bool wasStanding = session->playerState == PlayerLifeState::Normal && session->Hp() > 0U;
    session->SetHp(std::min<std::uint32_t>(
        hpValue, std::numeric_limits<std::uint16_t>::max()));
    if (session->Hp() == 0U &&
        session->statusEffects.Has(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Combo) - kCharacterStatusEffectIdBase)))
    {
        ClearNativeCombo(*this, *session, result.clientSends);
    }
    if (wasStanding && session->Hp() == 0U &&
        !KnockOutPlayer(session, CurrentMillisecondsUtc(), true, true, result.clientSends))
    {
        result.error = EventRuntimeError::MissingSession;
        result.clientSends.clear();
        return result;
    }
    // A fresh charaWork/stateAtQuicklyForAll follows every hp write.
    // without it the client bar keeps the pre-write value.
    static_cast<void>(AppendActorStateAtQuicklyForAll(
        result.clientSends, session->character->id));
    return result;
}

EventRuntimeResult MapRuntime::SetActorMaxHp(
    std::uint32_t sessionId,
    std::uint32_t hpValue)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    const std::uint16_t value = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(hpValue, std::numeric_limits<std::uint16_t>::max()));
    session->character->parameters.hpMax = value;
    session->character->parameters.hp    = value;
    if (!AppendActorStateAtQuicklyForAll(result.clientSends, session->character->id))
    {
        result.error = EventRuntimeError::PacketBuildFailed;
    }
    return result;
}

EventRuntimeResult MapRuntime::SetActorMp(
    std::uint32_t sessionId,
    std::uint32_t mpValue)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    CharacterCore&      character = *session->character;
    const std::uint32_t clamped   = std::min<std::uint32_t>(
        mpValue,
        character.parameters.mpMax);
    character.parameters.mp = static_cast<std::uint16_t>(std::min<std::uint32_t>(
        clamped,
        std::numeric_limits<std::uint16_t>::max()));
    if (!AppendActorStateAtQuicklyForAll(result.clientSends, character.id))
    {
        result.error = EventRuntimeError::PacketBuildFailed;
    }
    return result;
}

EventRuntimeResult MapRuntime::SetActorMaxMp(
    std::uint32_t sessionId,
    std::uint32_t mpValue)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    const std::uint16_t value = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(mpValue, std::numeric_limits<std::uint16_t>::max()));
    session->character->parameters.mpMax = value;
    session->character->parameters.mp    = value;
    if (!AppendActorStateAtQuicklyForAll(result.clientSends, session->character->id))
    {
        result.error = EventRuntimeError::PacketBuildFailed;
    }
    return result;
}

EventRuntimeResult MapRuntime::SetActorTp(
    std::uint32_t sessionId,
    std::uint32_t tpValue)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    session->character->parameters.tp = static_cast<std::uint16_t>(
        std::min<std::uint32_t>(tpValue, kTpCap));
    if (!AppendActorStateAtQuicklyForAll(
            result.clientSends, session->character->id))
    {
        result.error = EventRuntimeError::PacketBuildFailed;
    }
    return result;
}

MapPlayerDamageResult MapRuntime::DamagePlayer(
    const std::uint32_t    sessionId,
    const std::uint32_t    attackerActorId,
    const std::uint32_t    amount,
    const std::uint64_t    nowMillis,
    const DamageActionType actionType,
    const bool             isRanged,
    const std::uint8_t     hitDirection,
    const bool             wasCrit,
    const bool             allowRetaliation,
    const bool             mergeVengeance,
    const bool             applyLevelDelta,
    const bool             suppressGeneratedTp,
    const bool             stackRampage,
    const bool             absorbedHit)
{
    MapPlayerDamageResult result;
    MapSession*           session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        result.error = MapPlayerDamageError::MissingSession;
        return result;
    }

    if (!session->character.has_value())
    {
        result.error = MapPlayerDamageError::MissingCharacter;
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error = MapPlayerDamageError::PendingMedicine;
        return result;
    }

    if (session->playerState != PlayerLifeState::Normal)
    {
        return result;
    }
    // A Behest target never lands a hit on a player outside its roster.
    if (const MobState* attacker = mobs_.Get(attackerActorId);
        attacker != nullptr && attacker->engageContentGroupId != 0U && session->currentContentGroupId != attacker->engageContentGroupId)
    {
        return result;
    }
    const auto setStacks = [&](const bahamut::StatusEffect id, const std::uint64_t stacks)
    {
        const auto fullId = static_cast<std::uint32_t>(id);
        if (const StatusEffect* held = FindCombatStatus(session->statusEffects, fullId);
            held != nullptr && held->extra != stacks)
        {
            EventRuntimeResult updated = UpdateActorStatusEffect(
                sessionId, session->character->id, fullId, MapLuaStatusUpdateField::Extra, stacks, held->instanceGeneration, true);
            result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(updated.clientSends.begin()), std::make_move_iterator(updated.clientSends.end()));
        }
    };
    // A physical hit is a swing or a non-spell skill.
    const auto addRampageStack = [&]
    {
        if (stackRampage && (actionType == DamageActionType::AutoAttack || actionType == DamageActionType::Skill))
        {
            const auto stacks = static_cast<std::uint64_t>(StanceStacks(session->statusEffects, bahamut::StatusEffect::Rampage2));
            setStacks(bahamut::StatusEffect::Rampage2, std::min(stacks + 1U, kStanceStackCap));
        }
    };
    // A landed hit fully absorbed before it got here (Aegis Boon) takes no damage.
    if (absorbedHit && amount == 0U)
    {
        addRampageStack();
        return result;
    }
    // A DOT pulse neither interrupts natural reload nor grants defender TP.
    if (amount > 0U && actionType != DamageActionType::PoisonPulse)
    {
        session->naturalRecoveryInterrupted = true;
    }

    std::uint32_t       damageAmount = amount;
    const std::uint32_t currentHp    = session->character->parameters.hp;
    // Level difference scales outgoing damage before mitigation or reactions.
    // Mob swings carry their level factor in the Lua damage model instead.
    if (const MobState* attacker = mobs_.Get(attackerActorId);
        attacker != nullptr && applyLevelDelta)
    {
        const int    levelDelta = static_cast<int>(attacker->level) -
                                  static_cast<int>(std::max<std::uint16_t>(
                                      session->character->parameters.mainSkillLevel, 1U));
        const double mult =
            MobPlayerLevelDeltaMultiplier(attacker->isNotorious, levelDelta);
        damageAmount = static_cast<std::uint32_t>(std::min<double>(
            static_cast<double>(damageAmount) * mult,
            static_cast<double>(std::numeric_limits<std::uint32_t>::max())));
    }
    if (GetActorModifier(*session, session->character->id, kMinimumHpLockModifierId) != 0 &&
        currentHp > 0 && damageAmount >= currentHp)
    {
        damageAmount = currentHp - 1;
    }
    const NormalInventoryOwner reactionOwner(*session);
    damageAmount = ApplyPlayerDamageTakenReactions(
        *session, attackerActorId, actionType, isRanged, hitDirection, damageAmount, nowMillis, result.clientSends, allowRetaliation, mergeVengeance ? &result.vengeanceCounter : nullptr);
    session = reactionOwner.Find(sessions_);
    if (session == nullptr)
    {
        result.error = MapPlayerDamageError::MissingSession;
        result.clientSends.clear();
        return result;
    }
    const ApplyDamageOutcome outcome = ApplyDamageTo(*session, damageAmount);
    result.actualDamageTaken         = outcome.damageTaken;
    result.postReactionDamage        = damageAmount;

    if (outcome.currentHp == 0U)
    {
        if (!KnockOutPlayer(session, nowMillis, currentHp != 0U, false, result.clientSends))
        {
            result.error = MapPlayerDamageError::MissingSession;
            result.clientSends.clear();
            return result;
        }
        result.knockedOut = true;
    }
    else if (actionType != DamageActionType::PoisonPulse)
    {
        // A landed physical hit stacks Rampage even when Stoneskin absorbed all of it; only real damage clears Berserk.
        if (outcome.damageTaken > 0U)
        {
            setStacks(bahamut::StatusEffect::Berserk2, 0U);
        }
        if (outcome.damageTaken > 0U || amount > 0U)
        {
            addRampageStack();
        }
        const std::uint16_t level = session->character->parameters.mainSkillLevel;
        const std::uint16_t gain =
            damageAmount > 0U && !suppressGeneratedTp
                ? ScaleTpGain(
                      CalculatePlayerStyleDefenderTpGain(level, outcome.damageTaken),
                      ActiveMapSettings().playerTpGainMult)
                : 0U;
        MapRuntimeResult tpResult = AddTP(sessionId, gain);
        for (protocol::SubPacket& packet : tpResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
        TryInterruptPlayerCastFromDamage(
            *session,
            mobs_,
            sessions_,
            attackerActorId,
            outcome.damageTaken,
            nowMillis,
            result.clientSends,
            wasCrit);
        // Player-defender retaliation for landed physical AutoAttack/Skill
        // hits (spikes/counter). Spell hits stay out. Return damage
        // suppresses recursion.
        if (allowRetaliation && outcome.damageTaken > 0U &&
            session->character->parameters.hp > 0U &&
            ShouldRetaliate(actionType, isRanged, hitDirection, outcome.damageTaken))
        {
            const CharacterCore& defender     = *session->character;
            const std::uint32_t  spikesDamage = CalculateSpikesDamage(
                GetActorModifier(*session, defender.id, kSpikesModifierId),
                GetActorModifier(*session, defender.id, kSpikesPotencyModifierId));
            if (spikesDamage > 0U && mobs_.Get(attackerActorId) != nullptr)
            {
                MapMobDamageResult spikesResult = DamageMob(
                    attackerActorId, defender.id, spikesDamage, DamageActionType::AutoAttack, false, 1U, false);
                if (spikesResult.error == MapMobDamageError::OwnerLost)
                {
                    result.error = MapPlayerDamageError::MissingSession;
                    result.clientSends.clear();
                    return result;
                }
                for (protocol::SubPacket& packet : spikesResult.clientSends)
                {
                    result.clientSends.push_back(std::move(packet));
                }
                AppendRetaliationHit(
                    result.clientSends, defender.id, attackerActorId, spikesDamage);
            }
            const double counterChance = ClampCounterChance(GetActorModifier(
                *session, defender.id, kCounterChanceModifierId));
            if (counterChance > 0.0 &&
                RollCounterChance(defender.id, outcome.damageTaken, nowMillis) < counterChance &&
                mobs_.Get(attackerActorId) != nullptr)
            {
                const std::uint32_t counterDamage = CalculateCounterDamage(
                    GetActorModifier(*session, defender.id, kDamageModifierId),
                    defender.parameters.attack);
                if (counterDamage > 0U)
                {
                    MapMobDamageResult counterResult = DamageMob(
                        attackerActorId, defender.id, counterDamage, DamageActionType::AutoAttack, false, 1U, false);
                    if (counterResult.error == MapMobDamageError::OwnerLost)
                    {
                        result.error = MapPlayerDamageError::MissingSession;
                        result.clientSends.clear();
                        return result;
                    }
                    for (protocol::SubPacket& packet : counterResult.clientSends)
                    {
                        result.clientSends.push_back(std::move(packet));
                    }
                    AppendRetaliationHit(
                        result.clientSends, defender.id, attackerActorId, counterDamage);
                }
            }
        }
    }

    return result;
}

bool MapRuntime::KnockOutPlayer(
    MapSession*&                      session,
    const std::uint64_t               nowMillis,
    const bool                        applyWear,
    const bool                        mirrorToPeers,
    std::vector<protocol::SubPacket>& sends)
{
    if (applyWear && luaRuntime_ != nullptr)
    {
        const NormalInventoryOwner owner(*session);
        const auto                 worn = ApplyRevivalGearWear(sessions_, *luaRuntime_, *session, sends);
        session                         = owner.Find(sessions_);
        if (session == nullptr || !worn.has_value())
        {
            return false;
        }
        if (*worn)
        {
            static_cast<void>(RecalculatePlayerStats(*session));
        }
    }
    session->playerState  = PlayerLifeState::KO;
    session->deathTimerMs = kPlayerDeathTimerMs;
    session->koLastTickMs = nowMillis;

    const bool         wasMounted  = session->character->actorState == protocol::map::kSetActorStateMounted;
    EventRuntimeResult stateResult = ChangePlayerState(
        session->sessionId, protocol::map::kSetActorStateDead);
    if (!stateResult.Succeeded() || stateResult.clientSends.empty())
    {
        return true;
    }
    // A KO rider loses the mount, or Return would still find one. Ending a
    // rental with it is CALIBRATION.
    if (EventRuntimeResult dismounted = runtime_detail::DismountPlayer(*this, *session, false, true); dismounted.Succeeded())
    {
        stateResult.clientSends.insert(stateResult.clientSends.end(), std::make_move_iterator(dismounted.clientSends.begin()), std::make_move_iterator(dismounted.clientSends.end()));
    }
    // The KO 0x0134 gets the same X00/X01 companions a mob's death does,
    // since a bare 0x0134 does not animate. DEAD applies with command 21001.
    if (!wasMounted)
    {
        static_cast<void>(AppendWeaponStateFlushCompanions(
            stateResult.clientSends, session->character->id));
    }
    if (mirrorToPeers)
    {
        // Only the death pose is public. The rest of the state result is the player's own cleanup.
        std::vector<protocol::SubPacket> death;
        if (std::optional<protocol::SubPacket> pose = protocol::map::BuildSetActorStatePacket(
                session->character->id, protocol::map::kSetActorStateDead, protocol::map::kSetActorSubStateNone))
        {
            death.push_back(std::move(*pose));
        }
        static_cast<void>(AppendWeaponStateFlushCompanions(death, session->character->id));
        for (const std::uint32_t peerSessionId : CollectPlayerVisibilityPeers(*session))
        {
            const MapSession* peer = sessions_.GetSession(peerSessionId);
            if (peer != nullptr && peer->zoneInComplete && !peer->updatesLocked &&
                std::find(peer->knownPlayerActorIds.begin(), peer->knownPlayerActorIds.end(), session->character->id) !=
                    peer->knownPlayerActorIds.end())
            {
                AppendPendingSessionSends(peerSessionId, { death.begin(), death.end() });
            }
        }
    }
    sends.insert(sends.end(),
                 std::make_move_iterator(stateResult.clientSends.begin()),
                 std::make_move_iterator(stateResult.clientSends.end()));
    return true;
}

void MapRuntime::TickPlayerKO(const std::uint64_t nowMillis)
{
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        static_cast<void>(TickPlayerKOAt(sessionId, nowMillis));
    }
}

MapPlayerKOTickResult MapRuntime::TickPlayerKOAt(
    const std::uint32_t sessionId,
    const std::uint64_t nowMillis)
{
    MapPlayerKOTickResult tickResult;
    MapSession*           session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        tickResult.error = MapPlayerKOTickError::MissingSession;
        return tickResult;
    }
    // Reload owns the recipient's exact KO-clock before state until settlement.
    if (session->tonicMedicineRaisePending)
    {
        return tickResult;
    }

    if (session->returnRevivePending)
    {
        if (session->returnReviveAtMs != 0U && nowMillis >= session->returnReviveAtMs)
        {
            CompleteReturnRevive(*session);
        }
        return tickResult;
    }

    if (session->playerState != PlayerLifeState::KO)
    {
        return tickResult;
    }

    if (session->koLastTickMs == 0)
    {
        session->koLastTickMs = nowMillis;
        return tickResult;
    }

    const std::uint64_t elapsed =
        nowMillis > session->koLastTickMs ? nowMillis - session->koLastTickMs : 0U;
    session->koLastTickMs = nowMillis;

    if (elapsed >= session->deathTimerMs)
    {
        session->deathTimerMs = 0U;
    }
    else
    {
        session->deathTimerMs -= static_cast<std::uint32_t>(elapsed);
    }

    return tickResult;
}

void MapRuntime::CompleteReturnRevive(MapSession& session)
{
    session.returnRevivePending     = false;
    session.returnReviveAtMs        = 0U;
    session.raiseCommandLockUntilMs = 0U;
    // A trust has no homepoint return; it stays KO until raised.
    if (!session.character.has_value() || session.isClientless)
    {
        return;
    }
    const std::uint32_t              sessionId = session.sessionId;
    CharacterCore&                   character = *session.character;
    std::vector<protocol::SubPacket> sends;
    // Return refills HP and MP and wears gear; TP stays.
    character.parameters.hp = character.parameters.hpMax;
    character.parameters.mp = character.parameters.mpMax;
    if (luaRuntime_ != nullptr)
    {
        const NormalInventoryOwner owner(session);
        const auto                 worn = ApplyRevivalGearWear(sessions_, *luaRuntime_, session, sends);
        if (owner.Find(sessions_) == nullptr || !worn.has_value())
        {
            return;
        }
        if (*worn)
        {
            static_cast<void>(RecalculatePlayerStats(session));
        }
    }
    ReleaseKnockout(session);

    // Dead to passive, the HP refill, then the get-up last.
    EventRuntimeResult stateResult = ChangePlayerState(sessionId, protocol::map::kSetActorStatePassive);
    sends.insert(sends.end(), stateResult.clientSends.begin(), stateResult.clientSends.end());
    static_cast<void>(AppendActorStateAtQuicklyForAll(sends, character.id));
    EventRuntimeResult animationResult = PlayAnimationOnActor(sessionId, character.id, kRaiseAnimationId);
    sends.insert(sends.end(), animationResult.clientSends.begin(), animationResult.clientSends.end());
    AppendPendingSessionSends(sessionId, std::move(sends));
}

MapPlayerReviveResult MapRuntime::RevivePlayer(const std::uint32_t sessionId)
{
    MapSession* session = sessions_.GetSession(sessionId);
    if (session == nullptr)
    {
        MapPlayerReviveResult result;
        result.error = MapPlayerReviveError::MissingSession;
        return result;
    }
    // RevivePlayer is the Return path: the corpse releases to its homepoint.
    return ReviveSession(*session, false, true);
}

InPlaceRaisePreparation MapRuntime::PrepareInPlaceRaise(
    const MapSession& session, const bool suppressPenalty, const std::uint64_t nowMillis)
{
    InPlaceRaisePreparation pending;
    if (!session.character)
    {
        return pending;
    }
    const auto& character     = *session.character;
    const auto& params        = character.parameters;
    pending.ko                = session.playerState == PlayerLifeState::KO;
    pending.characterId       = character.id;
    pending.pendingAt         = nowMillis;
    pending.hp                = params.hp;
    pending.mp                = params.mp;
    pending.tp                = params.tp;
    pending.hpMax             = params.hpMax;
    pending.mpMax             = params.mpMax;
    pending.actorState        = character.actorState;
    pending.mainSkill         = params.mainSkill;
    pending.mainSkillLevel    = params.mainSkillLevel;
    pending.deathTimerMs      = session.deathTimerMs;
    pending.koLastTickMs      = session.koLastTickMs;
    pending.levelTenModifier  = GetActorModifier(session, character.id, kLevel10HalvesWeaknessDurationModifierId);
    constexpr auto weaknessId = static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness);
    constexpr auto brinkId    = static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath);
    for (const auto& row : character.statusEffects)
    {
        if (row.statusId != weaknessId && row.statusId != brinkId)
        {
            continue;
        }
        auto& selected = row.statusId == weaknessId ? pending.weaknessBefore : pending.brinkBefore;
        if (selected)
        {
            pending.namedRowsUnique = false;
        }
        else
        {
            selected = row;
        }
    }
    const auto* weakness       = session.statusEffects.Get(ToEffectId(weaknessId - kCharacterStatusEffectIdBase));
    const auto* brink          = session.statusEffects.Get(ToEffectId(brinkId - kCharacterStatusEffectIdBase));
    pending.weaknessGeneration = weakness ? weakness->instanceGeneration : 0U;
    pending.brinkGeneration    = brink ? brink->instanceGeneration : 0U;
    // Only active live penalties survive; stale saved rows remain part of PRE.
    pending.weaknessAfter = weakness ? pending.weaknessBefore : std::nullopt;
    pending.brinkAfter    = brink ? pending.brinkBefore : std::nullopt;
    pending.penalty       = GetRaisePenaltyPlan(suppressPenalty, weakness != nullptr, brink != nullptr, params.mainSkillLevel, pending.levelTenModifier > 0);
    if (pending.penalty.removeWeakness)
    {
        pending.weaknessAfter.reset();
    }
    if (pending.penalty.removeBrinkOfDeath)
    {
        pending.brinkAfter.reset();
    }
    if (pending.penalty.status != RaisePenaltyStatus::None)
    {
        const auto            id = pending.penalty.status == RaisePenaltyStatus::BrinkOfDeath ? brinkId : weaknessId;
        CharacterStatusEffect row{ id, pending.penalty.durationSeconds, 100U, 0U, 0U, 0U };
        (id == weaknessId ? pending.weaknessAfter : pending.brinkAfter) = row;
    }
    return pending;
}

InPlaceRaisePreparation MapRuntime::PrepareInPlaceTonicRaise(
    const MapSession& session, const std::uint64_t nowMillis)
{
    auto pending = PrepareInPlaceRaise(session, false, nowMillis);
    if (!session.character || !pending.ko || !pending.namedRowsUnique)
    {
        return pending;
    }
    // Preparation projects the same installed bonuses as the pending application.
    MapSession projected                = session;
    projected.tonicMedicineRaisePending = true;
    if (ProjectInPlaceTonicRaiseStats(*projected.character, projected, pending, nowMillis))
    {
        pending.hpMaxAfter = projected.character->parameters.hpMax;
        pending.mpMaxAfter = projected.character->parameters.mpMax;
        pending.mpAfter    = std::min(pending.mp, pending.mpMaxAfter);
    }
    return pending;
}

bool MapRuntime::ProjectInPlaceTonicRaiseStats(
    CharacterCore& character, const MapSession& recipient, const InPlaceRaisePreparation& pending, const std::uint64_t nowMillis)
{
    if (recipient.tonicMedicineRaisePending)
    {
        CharacterCore elapsed = character;
        if (!RecalculateCharacterStats(elapsed, nowMillis))
        {
            return false;
        }
        if (TonicRecipientProjectionHeld(recipient, elapsed.parameters))
        {
            // Held expiry keeps the installed ledger active only in this projection.
            for (const auto& bonus : character.attributeMedicineBonuses)
            {
                if (bonus.statusId == 0U)
                {
                    continue;
                }
                const auto row = std::find_if(character.statusEffects.begin(), character.statusEffects.end(), [&](const auto& value)
                                              {
                                                  return value.statusId == bonus.statusId;
                                              });
                if (row != character.statusEffects.end())
                {
                    if (!AttributeMedicineRowIsActive(*row, nowMillis))
                    {
                        row->extra = std::numeric_limits<std::uint64_t>::max();
                    }
                }
                else
                {
                    // Projection only; the HQ caps also cover NQ amounts.
                    auto installed = MakeAttributeMedicineRow(bonus.statusId, { bonus.primaryRequested, bonus.secondaryRequested }, 0U, true);
                    if (!installed)
                    {
                        return false;
                    }
                    installed->extra = std::numeric_limits<std::uint64_t>::max();
                    character.statusEffects.push_back(*installed);
                }
            }
        }
    }
    std::erase_if(character.statusEffects, [](const auto& row)
                  {
                      return row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness) ||
                             row.statusId == static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath);
                  });
    if (pending.weaknessAfter)
    {
        character.statusEffects.push_back(*pending.weaknessAfter);
    }
    if (pending.brinkAfter)
    {
        character.statusEffects.push_back(*pending.brinkAfter);
    }
    return RecalculateCharacterStats(character, nowMillis);
}

bool MapRuntime::TonicStatusCapacityAllows(const MapSession&                            recipient,
                                           const std::span<const CharacterStatusEffect> proposedRows) const
{
    if (!recipient.tonicMedicineRaisePending)
    {
        return true;
    }
    const MapRuntimeInventory::ResourceMedicineRecord* selected = nullptr;
    for (const auto& [ownerId, record] : Inventory().resourceMedicines_)
    {
        if (record->tonic && !record->published && record->transaction.state != ResourceMedicineState::Refused &&
            !(record->actionEnded && record->recipientSettled) &&
            record->tonic->recipientSessionId == recipient.sessionId &&
            record->tonic->pending.characterId == recipient.ActorId() &&
            record->tonic->recipientGeneration == recipient.registrationGeneration &&
            record->tonic->recipientWorldGeneration == recipient.worldRegistrationGeneration)
        {
            if (selected)
            {
                return false;
            }
            selected = record.get();
        }
    }
    if (!selected || !recipient.character)
    {
        return false;
    }
    MapSession proposed = recipient;
    proposed.character->statusEffects.assign(proposedRows.begin(), proposedRows.end());
    return PrepareTonicRaisePresentation(proposed, selected->tonic->pending).has_value();
}

std::optional<TonicRaisePresentation> MapRuntime::PrepareTonicRaisePresentation(
    const MapSession& recipient, const InPlaceRaisePreparation& pending) const
{
    if (!recipient.character || !pending.ko || !pending.namedRowsUnique || pending.hpMaxAfter == 0U ||
        recipient.ActorId() != pending.characterId)
    {
        return std::nullopt;
    }
    TonicRaisePresentation result;
    const auto             actorId    = pending.characterId;
    const auto             priorState = pending.actorState;
    constexpr auto         passive    = protocol::map::kSetActorStatePassive;
    if (priorState != passive)
    {
        const bool weaponFamily = priorState == protocol::map::kSetActorStateActive ||
                                  priorState == protocol::map::kSetActorStateDead || priorState == protocol::map::kSetActorStateDead2;
        if (weaponFamily)
        {
            if (!AppendPlayerModeChange(result.recipientSends, actorId, passive))
            {
                return std::nullopt;
            }
        }
        else
        {
            auto state = protocol::map::BuildSetActorStatePacket(actorId, passive, protocol::map::kSetActorSubStateNone);
            if (!state)
            {
                return std::nullopt;
            }
            result.recipientSends.push_back(std::move(*state));
            if (priorState == protocol::map::kSetActorStateSittingObject ||
                priorState == protocol::map::kSetActorStateSittingFloor)
            {
                auto                         begin = protocol::map::BuildCommandResultX00Packet(actorId, 0x72000062U, 0U);
                protocol::map::CommandResult selfHit;
                selfHit.targetId = actorId;
                selfHit.effectId = 1U;
                selfHit.hitNum   = 1U;
                auto mode        = protocol::map::BuildCommandResultX01Packet(actorId, 0x7C000062U, static_cast<std::uint16_t>(static_cast<std::uint32_t>(bahamut::Command::ResetOccupied)), selfHit);
                if (!begin || !mode)
                {
                    return std::nullopt;
                }
                result.recipientSends.push_back(std::move(*begin));
                result.recipientSends.push_back(std::move(*mode));
            }
            else if (priorState == protocol::map::kSetActorStateMounted &&
                     !AppendWeaponStateFlushCompanions(result.recipientSends, actorId))
            {
                return std::nullopt;
            }
        }
    }
    auto animation = protocol::map::BuildUnknown0xDAPacket(actorId, kRaiseAnimationId);
    if (!animation)
    {
        return std::nullopt;
    }
    result.recipientSends.push_back(std::move(*animation));
    auto regained = BuildRegainedConsciousnessRow(actorId, pending.hpMaxAfter);
    if (!regained)
    {
        return std::nullopt;
    }
    result.recipientSends.push_back(std::move(*regained));

    // This ordered copy is only a wire projection. No character or live status
    // owner is applied, and unrelated rows are never frozen into the outcome.
    auto       rows         = recipient.character->statusEffects;
    const auto appendStatus = [&](std::size_t slot, std::uint16_t id, std::uint32_t shownTime, bool replacesHeld = false)
    {
        if (slot >= protocol::map::kSetActorStatusAllCount)
        {
            return false;
        }
        const auto wireSlot = static_cast<std::uint16_t>(slot);
        auto       plan     = replacesHeld ? BuildActorStatusReplacementPlan(actorId, wireSlot, id, shownTime)
                                           : BuildActorStatusUpdatePlan(actorId, wireSlot, id, shownTime);
        if (!plan.Succeeded())
        {
            return false;
        }
        for (auto& entry : plan.entries)
        {
            if (!entry.packet)
            {
                return false;
            }
            result.statusSends.push_back(std::move(*entry.packet));
        }
        return true;
    };
    const auto remove = [&](std::uint32_t id)
    {
        const auto found = std::find_if(rows.begin(), rows.end(), [id](const auto& row)
                                        {
                                            return row.statusId == id;
                                        });
        if (found == rows.end())
        {
            return true;
        }
        const auto index     = static_cast<std::size_t>(found - rows.begin());
        const bool presented = found->PresentedStatusId().has_value();
        const auto vacated   = CountPresentedStatusEffects(rows, rows.size()) - (presented ? 1U : 0U);
        auto       slot      = CountPresentedStatusEffects(rows, index);
        const auto loss      = statusEffectCatalog_.FindLossText(id);
        if (loss && !loss->silentOnLoss && loss->lossTextId != 0U && !IsWithheldClientStatusId(id))
        {
            protocol::map::CommandResult row;
            row.targetId          = actorId;
            row.worldMasterTextId = loss->lossTextId;
            row.effectId          = runtime_detail::StatusRowEffectId(runtime_detail::kStatusLossRowEffectType, id);
            row.hitNum            = 1;
            auto packet           = protocol::map::BuildCommandResultX01Packet(actorId, kStatusLossAnimationId, 0U, row);
            if (!packet)
            {
                return false;
            }
            result.statusSends.push_back(std::move(*packet));
        }
        rows.erase(rows.begin() + index);
        if (!presented)
        {
            return true;
        }
        for (std::size_t position = index; position < rows.size(); ++position)
        {
            const auto clientId = rows[position].PresentedStatusId();
            if (clientId &&
                !appendStatus(slot++, *clientId, StatusShownTime(&recipient.statusEffects, rows[position], pending.pendingAt), true))
            {
                return false;
            }
        }
        return appendStatus(vacated, 0U, 0U);
    };
    constexpr auto weaknessId = static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness);
    constexpr auto brinkId    = static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath);
    if ((pending.penalty.removeWeakness || !pending.weaknessAfter) && !remove(weaknessId))
    {
        return std::nullopt;
    }
    if ((pending.penalty.removeBrinkOfDeath || !pending.brinkAfter) && !remove(brinkId))
    {
        return std::nullopt;
    }
    if (pending.penalty.status != RaisePenaltyStatus::None)
    {
        const auto& selected = pending.penalty.status == RaisePenaltyStatus::BrinkOfDeath
                                   ? pending.brinkAfter
                                   : pending.weaknessAfter;
        if (!selected || !selected->ClientStatusId())
        {
            return std::nullopt;
        }
        const auto existing = std::find_if(rows.begin(), rows.end(), [&](const auto& row)
                                           {
                                               return row.statusId == selected->statusId;
                                           });
        const auto index    = static_cast<std::size_t>(existing - rows.begin());
        if (index >= protocol::map::kSetActorStatusAllCount)
        {
            return std::nullopt;
        }
        // The penalty is a new application, so any live instance is ignored.
        const auto penaltyShown = StatusShownTime(StatusEffect::FromCharacterRow(*selected, pending.pendingAt));
        if (const auto clientId = selected->PresentedStatusId(); clientId &&
                                                                 !appendStatus(CountPresentedStatusEffects(rows, index), *clientId, penaltyShown))
        {
            return std::nullopt;
        }
    }
    result.recipientSends.insert(result.recipientSends.end(), result.statusSends.begin(), result.statusSends.end());
    return result;
}

bool MapRuntime::TonicRaiseOwnedStateMatches(
    const MapSession& recipient, const InPlaceRaisePreparation& pending, const bool applied, const std::uint64_t weaknessGeneration, const std::uint64_t brinkGeneration)
{
    if (!recipient.character || !pending.ko || !pending.namedRowsUnique)
    {
        return false;
    }
    const auto current = PrepareInPlaceRaise(recipient, false, pending.pendingAt);
    const auto sameRow = [](const auto& left, const auto& right)
    {
        return left.has_value() == right.has_value() && (!left ||
                                                         (left->statusId == right->statusId && left->duration == right->duration &&
                                                          left->magnitude == right->magnitude && left->tick == right->tick &&
                                                          left->tier == right->tier && left->extra == right->extra));
    };
    return current.namedRowsUnique && current.ko == !applied &&
           current.characterId == pending.characterId && current.hpMax == (applied ? pending.hpMaxAfter : pending.hpMax) &&
           current.mpMax == (applied ? pending.mpMaxAfter : pending.mpMax) && current.mainSkill == pending.mainSkill &&
           current.mainSkillLevel == pending.mainSkillLevel && current.levelTenModifier == pending.levelTenModifier &&
           current.hp == (applied ? pending.hpMaxAfter : pending.hp) &&
           current.mp == (applied ? pending.mpAfter : pending.mp) && current.tp == pending.tp &&
           current.actorState == (applied ? protocol::map::kSetActorStatePassive : pending.actorState) &&
           current.deathTimerMs == (applied ? 0U : pending.deathTimerMs) &&
           current.koLastTickMs == (applied ? 0U : pending.koLastTickMs) &&
           current.weaknessGeneration == weaknessGeneration && current.brinkGeneration == brinkGeneration &&
           sameRow(current.weaknessBefore, applied ? pending.weaknessAfter : pending.weaknessBefore) &&
           sameRow(current.brinkBefore, applied ? pending.brinkAfter : pending.brinkBefore);
}

bool MapRuntime::ApplyInPlaceTonicRaiseData(
    MapSession& recipient, const InPlaceRaisePreparation& pending, const std::uint64_t nowMillis)
{
    if (!TonicRaiseOwnedStateMatches(recipient, pending, false, pending.weaknessGeneration, pending.brinkGeneration))
    {
        return false;
    }
    // Re-project unrelated stats without changing the frozen resource outcome.
    CharacterCore projected = *recipient.character;
    if (!ProjectInPlaceTonicRaiseStats(projected, recipient, pending, nowMillis) ||
        projected.parameters.hpMax != pending.hpMaxAfter || projected.parameters.mpMax != pending.mpMaxAfter ||
        projected.parameters.mainSkill != pending.mainSkill || projected.parameters.mainSkillLevel != pending.mainSkillLevel)
    {
        return false;
    }
    constexpr auto weaknessId = static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness);
    constexpr auto brinkId    = static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath);
    auto&          rows       = recipient.character->statusEffects;
    const auto     remove     = [&](std::uint32_t id)
    {
        std::erase_if(rows, [id](const auto& row)
                      {
                          return row.statusId == id;
                      });
        static_cast<void>(recipient.statusEffects.Remove(ToEffectId(id - kCharacterStatusEffectIdBase)));
    };
    if (pending.penalty.removeWeakness || !pending.weaknessAfter)
    {
        remove(weaknessId);
    }
    if (pending.penalty.removeBrinkOfDeath || !pending.brinkAfter)
    {
        remove(brinkId);
    }
    if (pending.penalty.status != RaisePenaltyStatus::None)
    {
        const auto& selected = pending.penalty.status == RaisePenaltyStatus::BrinkOfDeath
                                   ? pending.brinkAfter
                                   : pending.weaknessAfter;
        if (!selected)
        {
            return false;
        }
        const auto existing = std::find_if(rows.begin(), rows.end(), [&](const auto& row)
                                           {
                                               return row.statusId == selected->statusId;
                                           });
        if (existing == rows.end())
        {
            rows.push_back(*selected);
        }
        else
        {
            *existing = *selected;
        }
        // Replacement owns a fresh generation even when Brink's row values are
        // equal. An unchanged named instance is never removed or re-added.
        recipient.statusEffects.Add(StatusEffect::FromCharacterRow(*selected, pending.pendingAt));
    }
    recipient.character->parameters               = projected.parameters;
    recipient.character->battleTemp               = projected.battleTemp;
    recipient.character->foodBonuses              = std::move(projected.foodBonuses);
    recipient.character->attributeMedicineBonuses = projected.attributeMedicineBonuses;
    recipient.character->parameters.hp            = pending.hpMaxAfter;
    recipient.character->parameters.mp            = pending.mpAfter;
    recipient.character->actorState               = protocol::map::kSetActorStatePassive;
    recipient.playerState                         = PlayerLifeState::Normal;
    recipient.deathTimerMs                        = 0U;
    recipient.koLastTickMs                        = 0U;
    CopyPlayerParametersToBattleEntity(recipient.character->parameters, recipient);
    return true;
}

bool MapRuntime::ApplyInPlaceTonicRaise(
    MapSession& recipient, const InPlaceRaisePreparation& pending, const std::uint64_t nowMillis)
{
    if (!ApplyInPlaceTonicRaiseData(recipient, pending, nowMillis))
    {
        return false;
    }
    for (const auto mobId : mobs_.MobIds())
    {
        mobs_.GetOrCreate(mobId).enmity.RemoveEntity(pending.characterId);
    }
    return true;
}

MapPlayerReviveResult MapRuntime::ReviveSession(
    MapSession& session,
    const bool  suppressPenalty,
    const bool  warpHome)
{
    MapPlayerReviveResult result;
    result.scope = session.ipcScope;
    if (!session.character.has_value())
    {
        result.error = MapPlayerReviveError::MissingCharacter;
        return result;
    }
    if (session.tonicMedicineRaisePending)
    {
        result.error = MapPlayerReviveError::PendingMedicine;
        return result;
    }

    if (session.playerState != PlayerLifeState::KO)
    {
        return result;
    }
    // A trust cannot warp through World, so a Return leaves it KO in place.
    if (warpHome && session.isClientless)
    {
        return result;
    }
    if (HasHeldDeathLostStatusEffect(session))
    {
        result.error = MapPlayerReviveError::PendingMedicine;
        return result;
    }

    const auto          pending   = !warpHome ? std::optional(PrepareInPlaceRaise(
                                                    session, suppressPenalty, CurrentMillisecondsUtc()))
                                              : std::nullopt;
    const std::uint32_t sessionId = session.sessionId;
    CharacterCore&      character = *session.character;
    // A knocked-out Behest member returns to the camp instead of the home point.
    const std::uint32_t                                 behestReturn      = warpHome ? BehestReturnAetheryte(session) : 0U;
    const std::uint32_t                                 reviveAetheryteId = behestReturn != 0U ? behestReturn : character.homepoint;
    const AetheryteSpawn*                               spawn             = warpHome && reviveAetheryteId != 0 ? aetheryteSpawns_.Lookup(reviveAetheryteId) : nullptr;
    std::optional<bahamut::ipc::WorldRequestZoneChange> zoneRequest;
    if (spawn && spawn->zoneId != character.currentZoneId)
    {
        const bahamut::ipc::ZoneTransferDestination destination{
            spawn->zoneId, 2, static_cast<float>(spawn->position.x), static_cast<float>(spawn->position.y), static_cast<float>(spawn->position.z), static_cast<float>(spawn->position.rotation)
        };
        zoneRequest = Movement().CreateZoneChangeRequest(sessionId, destination);
        if (!zoneRequest->requestId.Valid())
        {
            result.error = MapPlayerReviveError::PendingZoneChange;
            return result;
        }
    }
    // Raise keeps MP and TP. Return also refills MP and
    // wears gear; TP stays.
    character.parameters.hp = pending ? pending->hpMax : character.parameters.hpMax;
    if (warpHome)
    {
        character.parameters.mp = character.parameters.mpMax;
        if (luaRuntime_ != nullptr)
        {
            const NormalInventoryOwner owner(session);
            const auto                 worn = ApplyRevivalGearWear(sessions_, *luaRuntime_, session, result.clientSends);
            if (owner.Find(sessions_) == nullptr || !worn.has_value())
            {
                if (zoneRequest)
                {
                    Movement().DiscardQueuedZoneChangeRequest(*zoneRequest);
                }
                result.error = MapPlayerReviveError::MissingSession;
                result.clientSends.clear();
                return result;
            }
            if (*worn)
            {
                static_cast<void>(RecalculatePlayerStats(session));
            }
        }
    }

    // A sweep that a hold refused at the KO has no tick left once alive.
    ClearDeathLostStatusEffects(session, result.clientSends);
    ReleaseKnockout(session);

    if (warpHome)
    {
        session.raiseCommandLockUntilMs = 0U;
    }

    EventRuntimeResult stateResult = ChangePlayerState(
        sessionId, protocol::map::kSetActorStatePassive);
    if (stateResult.Succeeded())
    {
        for (protocol::SubPacket& packet : stateResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }

    EventRuntimeResult animationResult =
        PlayAnimationOnActor(sessionId, character.id, kRaiseAnimationId);
    if (animationResult.Succeeded())
    {
        for (protocol::SubPacket& packet : animationResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
    // A Return that stays in place for want of a homepoint sends no line.
    if (!warpHome)
    {
        if (std::optional<protocol::SubPacket> regained = BuildRegainedConsciousnessRow(character.id, character.parameters.hp))
        {
            result.clientSends.push_back(std::move(*regained));
        }
    }

    if (!warpHome)
    {
        result.warpKind = MapPlayerReviveWarpKind::InPlace;
    }
    else if (spawn == nullptr)
    {
        result.warpKind = MapPlayerReviveWarpKind::InPlace;
    }
    else if (spawn->zoneId == character.currentZoneId)
    {
        result.warpAetheryteId = reviveAetheryteId;
        result.warpZoneId      = spawn->zoneId;

        SameZoneMovePlan plan = PlanSameZoneMove(session, spawn->position, 2);
        if (plan.Succeeded())
        {
            for (const SameZoneMoveEntry& entry : plan.entries)
            {
                if (entry.HasPacket())
                {
                    protocol::SubPacket packet = *entry.packet;
                    packet.header.targetId     = sessionId;
                    result.clientSends.push_back(std::move(packet));
                }
            }
            SameZoneMoveApplyResult applyResult =
                ApplySameZoneMovePlan(session, players_, plan);
            if (applyResult.Succeeded() ||
                applyResult.error == SameZoneMoveApplyError::PlayerRegistryFailed)
            {
                static_cast<void>(Movement().StagePositionPersistence(session));
            }
            result.warpKind = MapPlayerReviveWarpKind::SameZone;
        }
        else
        {
            result.warpKind = MapPlayerReviveWarpKind::InPlace;
        }
    }
    else
    {
        result.warpAetheryteId = reviveAetheryteId;
        result.warpZoneId      = spawn->zoneId;

        AppendMapBackendSend(result, result.scope, *zoneRequest);
        character.destinationZoneId    = spawn->zoneId;
        character.destinationSpawnType = 2;
        character.position             = spawn->position;
        static_cast<void>(Movement().StagePositionPersistence(session));
        result.warpKind = MapPlayerReviveWarpKind::CrossZone;
    }

    const auto appendStatusSends = [&result](EventRuntimeResult& statusResult)
    {
        if (statusResult.Succeeded())
        {
            for (protocol::SubPacket& packet : statusResult.clientSends)
            {
                result.clientSends.push_back(std::move(packet));
            }
        }
    };

    const RaisePenaltyPlan penaltyPlan = pending ? pending->penalty : GetRaisePenaltyPlan(suppressPenalty, session.statusEffects.Has(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness) - kCharacterStatusEffectIdBase)), session.statusEffects.Has(ToEffectId(static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath) - kCharacterStatusEffectIdBase)), character.parameters.mainSkillLevel, GetActorModifier(session, character.id, kLevel10HalvesWeaknessDurationModifierId) > 0);
    if (penaltyPlan.removeWeakness)
    {
        EventRuntimeResult removeResult = RemoveActorStatusEffect(
            sessionId, character.id, static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness), 0U, false, 0U);
        appendStatusSends(removeResult);
    }
    if (penaltyPlan.removeBrinkOfDeath)
    {
        EventRuntimeResult removeResult = RemoveActorStatusEffect(
            sessionId, character.id, static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath), 0U, false, 0U);
        appendStatusSends(removeResult);
    }
    if (penaltyPlan.status != RaisePenaltyStatus::None)
    {
        const std::uint32_t penaltyStatusId =
            penaltyPlan.status == RaisePenaltyStatus::BrinkOfDeath
                ? static_cast<std::uint32_t>(bahamut::StatusEffect::BrinkOfDeath)
                : static_cast<std::uint32_t>(bahamut::StatusEffect::Weakness);
        EventRuntimeResult penaltyResult = AddActorStatusEffect(
            sessionId,
            character.id,
            penaltyStatusId,
            0U,
            100U,
            penaltyPlan.durationSeconds,
            0U);
        appendStatusSends(penaltyResult);
    }

    return result;
}

void MapRuntime::ReleaseKnockout(MapSession& session)
{
    ClearConfirmationOffer(session, false);
    if (session.character.has_value())
    {
        for (const std::uint32_t mobId : mobs_.MobIds())
        {
            mobs_.GetOrCreate(mobId).enmity.RemoveEntity(session.character->id);
        }
    }

    session.playerState  = PlayerLifeState::Normal;
    session.deathTimerMs = 0U;
    session.koLastTickMs = 0U;
}

void MapRuntime::TickPassiveRegen(const std::uint64_t /*nowMillis*/)
{
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value())
        {
            continue;
        }
        const bool moved       = std::exchange(session->naturalRecoveryMoved, false);
        const bool interrupted = std::exchange(session->naturalRecoveryInterrupted, false);
        const bool engaged =
            session->isAutoAttackEnabled && session->attackTarget != protocol::map::kSetTargetNoAttackTarget;
        if (session->playerState != PlayerLifeState::Normal || session->Hp() == 0U || engaged ||
            session->character->actorState != protocol::map::kSetActorStatePassive)
        {
            session->naturalRecoveryStep = 0U;
            continue;
        }

        // A hit or command since the last tick forfeits this tick, in combat or
        // not. Moving forfeits it only in combat; out of combat it holds the
        // ramp at its first step.
        const bool fighting = PlayerHasMobEnmity(*session, mobs_);
        if (interrupted || moved)
        {
            session->naturalRecoveryStep = 0U;
            if (interrupted || fighting)
            {
                continue;
            }
        }
        const std::span<const std::uint32_t> ramp =
            fighting ? std::span<const std::uint32_t>(kInCombatRecoveryRamp)
                     : std::span<const std::uint32_t>(kOutOfCombatRecoveryRamp);
        const std::size_t   step     = std::min<std::size_t>(session->naturalRecoveryStep, ramp.size() - 1U);
        const std::uint32_t permille = ramp[step];
        session->naturalRecoveryStep = static_cast<std::uint8_t>(std::min<std::size_t>(step + 1U, ramp.size() - 1U));

        CharacterParameters& parameters = session->character->parameters;
        const std::uint16_t  previousHp = parameters.hp;
        const std::uint16_t  previousMp = parameters.mp;
        if (parameters.hp < parameters.hpMax && !session->HasMinimumHpLock())
        {
            session->SetHp(std::min<std::uint32_t>(
                static_cast<std::uint32_t>(parameters.hp) + parameters.hpMax * permille / 1000U,
                parameters.hpMax));
        }
        if (parameters.mp < parameters.mpMax)
        {
            parameters.mp = static_cast<std::uint16_t>(std::min<std::uint32_t>(
                static_cast<std::uint32_t>(parameters.mp) + parameters.mpMax * permille / 1000U,
                parameters.mpMax));
        }
        if (parameters.hp != previousHp || parameters.mp != previousMp)
        {
            std::vector<protocol::SubPacket> sends;
            static_cast<void>(AppendActorStateAtQuicklyForAll(sends, session->character->id));
            // Queued sends are not mirrored on the way out, and peers' party gauges read this work.
            MirrorPeerVisibleSends(sessionId, sends);
            AppendPendingSessionSends(sessionId, std::move(sends));
        }
    }
}

void MapRuntime::TickPassiveTpDecay(const std::uint64_t /*nowMillis*/)
{
    for (const std::uint32_t sessionId : sessions_.SessionIds())
    {
        MapSession* session = sessions_.GetSession(sessionId);
        if (session == nullptr || !session->character.has_value() ||
            session->playerState != PlayerLifeState::Normal)
        {
            continue;
        }
        const bool engaged =
            session->isAutoAttackEnabled && session->attackTarget != protocol::map::kSetTargetNoAttackTarget;
        CharacterCore& character = *session->character;
        if (engaged || character.actorState != protocol::map::kSetActorStatePassive ||
            character.parameters.tp == 0U)
        {
            continue;
        }

        const std::uint16_t previousTp = character.parameters.tp;
        MapRuntimeResult    tpResult   = AddTP(sessionId, -kOutOfCombatTpDecayPerTick);
        if (character.parameters.tp != previousTp)
        {
            static_cast<void>(AppendActorStateAtQuicklyForAll(tpResult.clientSends, character.id));
        }
        if (!tpResult.clientSends.empty())
        {
            MirrorPeerVisibleSends(sessionId, tpResult.clientSends);
            AppendPendingSessionSends(sessionId, std::move(tpResult.clientSends));
        }
    }
}

bool MapRuntime::InitializeLoginResources(MapSession& session)
{
    if (!RecalculatePlayerStats(session))
    {
        return false;
    }
    if (!session.isLogin || session.loginResourcesInitialized)
    {
        return true;
    }
    session.loginResourcesInitialized = true;
    if (session.playerState == PlayerLifeState::Normal && session.Hp() != 0U)
    {
        CharacterParameters& parameters = session.character->parameters;
        session.SetHp(parameters.hpMax);
        parameters.mp = parameters.mpMax;
        RefreshLuaPlayersInWorld();
    }
    return true;
}

bool MapRuntime::RecalculatePlayerStats(MapSession& session)
{
    if (!session.character)
    {
        return false;
    }
    if (session.tonicMedicineRaisePending)
    {
        CharacterCore projected = *session.character;
        if (!RecalculateCharacterStats(projected))
        {
            return false;
        }
        if (TonicRecipientProjectionHeld(session, projected.parameters))
        {
            return true; // Defer this projection while unrelated expiry continues.
        }
        *session.character = std::move(projected);
    }
    else if (!RecalculateCharacterStats(*session.character))
    {
        return false;
    }
    CopyPlayerParametersToBattleEntity(session.character->parameters, session);
    RefreshLuaPlayersInWorld();
    return true;
}

bool MapRuntime::RecalculateCharacterStats(CharacterCore& character)
{
    return RecalculateCharacterStats(character, CurrentMillisecondsUtc());
}

bool MapRuntime::RecalculateCharacterStats(CharacterCore& character, const std::uint64_t nowMillis)
{
    // Refuse corrupt owned rows before changing installed projection ledgers.
    for (const auto& family : kAttributeMedicineFamilies)
    {
        const CharacterStatusEffect* selected = nullptr;
        for (const auto& row : character.statusEffects)
        {
            if (row.statusId == family.statusId)
            {
                if (selected != nullptr || !DecodeAttributeMedicineRow(row))
                {
                    return false;
                }
                selected = &row;
            }
        }
    }
    // Stats are projected from the owned item instance, never from the
    // vector slot cached on an equipment entry.  Reconcile before Lua reads
    // the active equipment so every caller observes the current package.
    const auto                          wellFed = FindCharacterStatusEffectIndex(character, static_cast<std::uint32_t>(bahamut::StatusEffect::WellFed));
    std::optional<MapLuaFoodDefinition> food;
    // Extra zero marks an EXP-only effect. Preserve unknown source rows.
    if (wellFed && character.statusEffects[*wellFed].extra != 0)
    {
        if (!luaRuntime_ || character.statusEffects[*wellFed].extra > std::numeric_limits<std::uint32_t>::max())
        {
            return false;
        }
        food = luaRuntime_->FindFoodData(static_cast<std::uint32_t>(character.statusEffects[*wellFed].extra));
        if (!food)
        {
            return false;
        }
    }
    // Project from the bounded allocation so installed stats never include
    // points the active class level cannot hold.
    if (levelGrowth_.has_value())
    {
        static_cast<void>(BoundCharacterAttributeAllocation(*levelGrowth_, character));
    }
    const auto previous = character.parameters;
    ClearPlayerAttributeMedicineBonuses(character);
    ClearPlayerFoodBonuses(character);
    RefreshEquipmentItemReferences(character);
    const auto equipment = luaRuntime_ == nullptr
                               ? std::optional<PlayerEquipmentBonuses>(PlayerEquipmentBonuses{})
                               : luaRuntime_->CalculateEquipmentBonuses(character);
    if (!equipment.has_value() ||
        !RecalculatePlayerParameters(character, *equipment, CollectPlayerTraitBonuses(character, commandAcquisition_)))
    {
        return false;
    }

    std::vector<CharacterFoodBonus> bonuses;
    if (food)
    {
        const bool highQuality = character.statusEffects[*wellFed].tier == kHqWellFedTier;
        const auto hqPercent   = HqConsumableEffectPercent(food->itemId);
        for (auto attribute : food->attributes)
        {
            if (highQuality)
            {
                for (auto* value : { &attribute.flat, &attribute.percent, &attribute.cap })
                {
                    if (*value)
                    {
                        *value = static_cast<std::int32_t>(HqConsumableAmount(static_cast<std::uint32_t>(**value), hqPercent));
                    }
                }
            }

            const auto base = PlayerFoodParameter(character.parameters, attribute.modifierId);
            if (!base)
            {
                return false;
            }
            std::int64_t amount = attribute.flat.value_or(0);
            if (attribute.percent)
            {
                const std::int64_t numerator = static_cast<std::int64_t>(*base) * *attribute.percent;
                amount                       = numerator / 100;
                if (numerator > 0 && amount == 0)
                {
                    amount = 1;
                }
                amount = std::min<std::int64_t>(amount, *attribute.cap);
            }
            bonuses.push_back({ attribute.modifierId, static_cast<std::int32_t>(amount) });
        }
    }
    const auto basePrevious = character.parameters;
    if (!ApplyPlayerFoodBonuses(character, bonuses, basePrevious))
    {
        return false;
    }
    return ApplyPlayerAttributeMedicineBonuses(character, previous, nowMillis);
}

bool MapRuntime::AppendPlayerStatProperties(
    std::vector<protocol::SubPacket>& sends,
    const std::uint32_t               actorId)
{
    const MapSession* session = sessions_.FindSessionByCharacterId(actorId);
    return session != nullptr && AppendPlayerStatProperties(sends, *session);
}

bool MapRuntime::AppendPlayerStatProperties(
    std::vector<protocol::SubPacket>& sends,
    const MapSession&                 ownerSession)
{
    const MapSession* session = &ownerSession;
    const auto        actorId = session->character.has_value() ? session->character->id : 0;
    if (!session->character.has_value())
    {
        return false;
    }
    const CharacterParameters& parameters = session->character->parameters;
    if (!AppendCharaStateAtQuicklyForAll(sends, actorId, parameters.hp, parameters.hpMax, parameters.mp, parameters.mpMax, parameters.tp))
    {
        return false;
    }
    const std::array<protocol::map::SetActorPropertyValue, 12> values = {
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[3]"), parameters.strength),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[4]"), parameters.vitality),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[5]"), parameters.dexterity),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[6]"), parameters.intelligence),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[7]"), parameters.mind),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[8]"), parameters.piety),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[9]"), parameters.fireResistance),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[10]"), parameters.iceResistance),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[11]"), parameters.windResistance),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[12]"), parameters.earthResistance),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[13]"), parameters.lightningResistance),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[14]"), parameters.waterResistance),
    };
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetActorPropertyValuesPacket(
            actorId,
            protocol::map::kCharaBattleParameterName,
            values);
    if (!packet.has_value())
    {
        return false;
    }
    const std::uint16_t sheetAttack  = SheetAttackRating(*session);
    const std::uint16_t sheetDefense = SheetDefenseRating(*session);
    const std::array    ratings      = {
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[15]"), parameters.accuracy),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[16]"), parameters.evasion),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[17]"), sheetAttack),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[18]"), sheetDefense),
        // Lua index 24 (Attack Magic Potency) is wire element 23. xivl-decomp:docs/script/status-attributes-key-items.md
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[23]"), session->character->battleTemp.generalParameters[23]),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[24]"), parameters.healingMagicPotency),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[25]"), parameters.enhancementMagicPotency),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[26]"), parameters.enfeeblingMagicPotency),
        // Lua indices 28-29 are wire elements 27-28. xivl-decomp:docs/script/status-attributes-key-items.md
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[27]"), session->character->battleTemp.generalParameters[27]),
        protocol::map::MakeSetActorPropertyUInt16(hash::MurmurHash2("charaWork.battleTemp.generalParameter[28]"), session->character->battleTemp.generalParameters[28]),
    };
    // The original attributes and these ratings exceed one property's byte budget.
    auto ratingPacket = protocol::map::BuildSetActorPropertyValuesPacket(
        actorId, protocol::map::kCharaBattleParameterName, ratings);
    if (!ratingPacket.has_value())
    {
        return false;
    }
    // Crafting and gathering values (wire elements 29-34), so food and other changes refresh them without a zone-in.
    const auto craftGatherAt = [&](std::size_t element)
    {
        return protocol::map::MakeSetActorPropertyUInt16(
            hash::MurmurHash2("charaWork.battleTemp.generalParameter[" + std::to_string(element) + "]"),
            session->character->battleTemp.generalParameters[element]);
    };
    const std::array craftGather = {
        craftGatherAt(29), craftGatherAt(30), craftGatherAt(31), craftGatherAt(32), craftGatherAt(33), craftGatherAt(34)
    };
    auto craftGatherPacket = protocol::map::BuildSetActorPropertyValuesPacket(
        actorId, protocol::map::kCharaBattleParameterName, craftGather);
    if (!craftGatherPacket.has_value())
    {
        return false;
    }
    // xivl-captures:studies/property-stream-hash-catalog/derived/property-records.csv, records 24, 667 and 8461.
    const std::uint8_t isRemainBonusPoint = HasUnspentBonusPoints(*session) ? 1 : 0;
    const std::array   consoleTray        = {
        protocol::map::MakeSetActorPropertyByte(hash::MurmurHash2("playerWork.isRemainBonusPoint"), isRemainBonusPoint)
    };
    auto consoleTrayPacket = protocol::map::BuildSetActorPropertyValuesPacket(
        actorId, kPlayerConsoleTrayTarget, consoleTray);
    if (!consoleTrayPacket.has_value())
    {
        return false;
    }
    sends.push_back(std::move(*packet));
    sends.push_back(std::move(*ratingPacket));
    sends.push_back(std::move(*craftGatherPacket));
    sends.push_back(std::move(*consoleTrayPacket));
    return true;
}

MapRuntimeResult MapRuntime::AddTP(
    std::uint32_t sessionId,
    std::int32_t  delta)
{
    MapRuntimeResult result;
    MapSession*      session = sessions_.GetSession(sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        result.error = MapRuntimeError::MissingSession;
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error                    = MapRuntimeError::CharacterSaveFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    const std::uint16_t previousTp    = session->character->parameters.tp;
    const std::int32_t  minimumTpLock = GetActorModifier(
        *session, session->character->id, kMinimumTpLockModifierId);

    std::int32_t newTp = static_cast<std::int32_t>(previousTp) + delta;
    if (newTp < minimumTpLock)
    {
        newTp = minimumTpLock;
    }
    if (newTp > static_cast<std::int32_t>(kTpCap))
    {
        newTp = static_cast<std::int32_t>(kTpCap);
    }
    if (newTp < 0)
    {
        newTp = 0;
    }

    session->character->parameters.tp = static_cast<std::uint16_t>(newTp);

    if (previousTp < kTpThresholdSignalValue && static_cast<std::uint16_t>(newTp) >= kTpThresholdSignalValue)
    {
        MapRuntimeResult signalResult =
            ResumeLuaSignal(sessionId, "tpOver1000");
        for (protocol::SubPacket& packet : signalResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }

    return result;
}

MapRuntimeResult MapRuntime::AddMP(
    std::uint32_t sessionId,
    std::int32_t  delta)
{
    MapRuntimeResult result;
    MapSession*      session = sessions_.GetSession(sessionId);
    if (session == nullptr || !session->character.has_value())
    {
        result.error = MapRuntimeError::MissingSession;
        return result;
    }
    if (session->tonicMedicineRaisePending)
    {
        result.error                    = MapRuntimeError::CharacterSaveFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return result;
    }

    const std::uint16_t previousMp = session->character->parameters.mp;

    std::int32_t newMp = static_cast<std::int32_t>(previousMp) + delta;
    if (newMp > static_cast<std::int32_t>(session->character->parameters.mpMax))
    {
        newMp = static_cast<std::int32_t>(session->character->parameters.mpMax);
    }
    if (newMp < 0)
    {
        newMp = 0;
    }

    session->character->parameters.mp = static_cast<std::uint16_t>(newMp);

    return result;
}

bool MapRuntime::ApplyLuaWorldManagerToggleImmortal(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* target = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr || !target->character.has_value())
    {
        SetLuaActionFailure(result, status, "WorldManagerToggleImmortal");
        return false;
    }
    const std::int32_t current = GetActorModifier(*target, action.actorId, kMinimumHpLockModifierId);
    const bool         enabled = current == 0;
    SetActorModifier(*target, action.actorId, kMinimumHpLockModifierId, enabled ? 1 : 0);

    std::string message = "Immortality ";
    message += enabled ? "enabled" : "disabled";
    message += " for ";
    message += target->character->name;
    message += ".";
    if (!AppendCommandEcho(
            status.characterId,
            protocol::map::kMessageTypeSystem,
            "[immortal] ",
            message,
            result.clientSends))
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    return true;
}

bool MapRuntime::ApplyLuaWorldManagerToggleGmBadge(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* target = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr || !target->character.has_value())
    {
        SetLuaActionFailure(result, status, "WorldManagerToggleGmBadge");
        return false;
    }

    const bool enabled = !target->character->gmBadge;
    if (!SaveGmBadge(target->character->id, enabled).Succeeded())
    {
        result.error                    = MapRuntimeError::CharacterSaveFailed;
        result.characterRepositoryError = CharacterRepositoryError::TransactionFailed;
        return false;
    }
    target->character->gmBadge = enabled;

    // The client replaces its whole status word, so the target's own client
    // needs the packet too; the peer broadcast excludes it.
    std::optional<protocol::SubPacket> icon =
        protocol::map::BuildSetActorIconPacket(target->ActorId(), PlayerNetStatus(*target));
    if (!icon.has_value() || !BroadcastPlayerNetStatus(*target))
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    AppendPendingSessionSends(target->sessionId, { std::move(*icon) });

    std::string message = "GM badge ";
    message += enabled ? "enabled" : "disabled";
    message += " for ";
    message += target->character->name;
    message += ".";
    if (!AppendCommandEcho(
            status.characterId,
            protocol::map::kMessageTypeSystem,
            "[togglegm] ",
            message,
            result.clientSends))
    {
        result.error = MapRuntimeError::PacketBuildFailed;
        return false;
    }
    return true;
}

namespace runtime_detail
{

inline constexpr std::uint32_t kWeaponStateFlushAnimX00 = 0x7C000062U;

[[nodiscard]] bool AppendWeaponStateFlushCompanions(
    std::vector<protocol::SubPacket>& sends,
    std::uint32_t                     actorId)
{
    std::optional<protocol::SubPacket> commandBegin =
        protocol::map::BuildCommandResultX00Packet(
            actorId,
            kWeaponStateFlushAnimX00,
            0);

    protocol::map::CommandResult selfHit;
    selfHit.targetId = actorId;
    selfHit.hitNum   = 1;
    selfHit.effectId = 1;
    std::optional<protocol::SubPacket> modeChange =
        protocol::map::BuildCommandResultX01Packet(
            actorId,
            kWeaponStateFlushAnimX01,
            static_cast<std::uint32_t>(bahamut::Command::ActiveMode),
            selfHit);

    if (!commandBegin.has_value() || !modeChange.has_value())
    {
        return false;
    }

    sends.push_back(std::move(*commandBegin));
    sends.push_back(std::move(*modeChange));
    return true;
}

[[nodiscard]] ApplyDamageOutcome ApplyDamageTo(
    BattleEntity& target,
    std::uint32_t amount) noexcept
{
    const std::uint32_t previousHp = target.Hp();
    target.SetHp(previousHp > amount ? previousHp - amount : 0U);
    // SetHp owns the MinimumHpLock floor, so the stored value -- not the
    // subtraction -- decides whether this hit was lethal.
    const std::uint32_t currentHp = target.Hp();
    return {
        previousHp,
        currentHp,
        previousHp - currentHp,
    };
}

// Retaliation applies to landed physical, non-ranged, non-rear hits. Spell
// reactions fire separately through onDamageTaken.
[[nodiscard]] bool ShouldRetaliate(
    DamageActionType actionType, bool isRanged, std::uint8_t hitDirection, std::uint32_t incomingDamage) noexcept
{
    if (incomingDamage == 0U || isRanged || hitDirection == kHitDirectionRear)
    {
        return false;
    }
    return actionType == DamageActionType::AutoAttack ||
           actionType == DamageActionType::Skill;
}

[[nodiscard]] double RollCounterChance(
    std::uint32_t defenderActorId, std::uint32_t incomingDamage, std::uint64_t nowMillis) noexcept
{
    const std::uint64_t mix = hash::SplitMix64(
        nowMillis ^ (static_cast<std::uint64_t>(defenderActorId) << 32) ^ incomingDamage);
    return static_cast<double>(mix >> 11) * (100.0 / 9007199254740992.0);
}

// KO and Return share level-scaled wear, independent of mob-kill wear.
std::optional<bool> ApplyRevivalGearWear(
    MapSessionContainer&              sessions,
    IMapLuaRuntime&                   luaRuntime,
    MapSession&                       member,
    std::vector<protocol::SubPacket>& sends)
{
    // A trust's gear has no rows to wear.
    if (member.isClientless)
    {
        return false;
    }
    if (!AirshipInventoryReady(member) || !member.character.has_value())
    {
        return false;
    }
    CharacterCore&        character = *member.character;
    CharacterItemPackage* normalItems =
        FindCharacterItemPackage(character, kCharacterItemPackageNormal);
    if (normalItems == nullptr)
    {
        return false;
    }

    const auto                      reduction   = GetActorModifier(member, character.id, kReducedDurabilityLossModifierId);
    bool                            newlyBroken = false;
    std::vector<InventoryOperation> operations;
    for (const CharacterEquipmentEntry& entry : character.activeEquipment.entries)
    {
        if (entry.serverItemId == 0 ||
            (member.synthesisTransaction && member.synthesisTransaction->transaction.ClaimsItem(entry.serverItemId)))
        {
            continue;
        }
        const auto found = std::find_if(
            normalItems->items.begin(),
            normalItems->items.end(),
            [&entry](const CharacterInventoryItem& item)
            {
                return item.serverItemId == entry.serverItemId;
            });
        if (found == normalItems->items.end() || !found->modifiers.has_value() ||
            found->modifiers->durability == 0U)
        {
            continue;
        }
        const std::optional<MapLuaItemEntry> catalog =
            luaRuntime.FindItemData(found->itemId);
        if (!catalog.has_value() || catalog->durability == 0)
        {
            continue;
        }
        const std::uint32_t oldDurability = found->modifiers->durability;
        const std::uint32_t loss          = RevivalDurabilityLoss(
            catalog->durability, character.parameters.mainSkillLevel, reduction);
        const std::uint32_t newDurability = oldDurability > loss ? oldDurability - loss : 0U;
        if (newDurability == oldDurability)
        {
            continue;
        }
        newlyBroken = newlyBroken || newDurability == 0U;

        InventoryOperation operation;
        operation.kind               = InventoryOperationKind::UpdateItemWear;
        operation.packageId          = kCharacterItemPackageNormal;
        operation.slot               = static_cast<std::uint16_t>(std::distance(
            normalItems->items.begin(), found));
        operation.serverItemId       = found->serverItemId;
        operation.itemId             = found->itemId;
        operation.expectedDurability = oldDurability;
        operation.targetDurability   = newDurability;
        operation.expectedSpiritbond = found->modifiers->spiritbind;
        operation.targetSpiritbond   = found->modifiers->spiritbind;
        operations.push_back(operation);
    }
    if (operations.empty())
    {
        return false;
    }

    const NormalInventoryOwner owner(member);
    EventRuntimeResult         applied = ApplyInventoryOperationsWithPersistence(
        sessions,
        member,
        character.id,
        std::span<const InventoryOperation>(operations.data(), operations.size()));
    if (owner.Find(sessions) == nullptr)
    {
        return std::nullopt;
    }
    if (!applied.Succeeded())
    {
        return false;
    }
    sends.insert(
        sends.end(),
        std::make_move_iterator(applied.clientSends.begin()),
        std::make_move_iterator(applied.clientSends.end()));
    return newlyBroken;
}

} // namespace runtime_detail

[[nodiscard]] std::optional<std::uint16_t> ResolveAttackerCombatLevel(
    MobRegistry&         mobs,
    MapSessionContainer& sessions,
    const std::uint32_t  attackerActorId)
{
    if (const MobState* attacker = mobs.Get(attackerActorId); attacker != nullptr)
    {
        return attacker->level;
    }
    if (MapSession* attackerSession = sessions.FindSessionByCharacterId(attackerActorId);
        attackerSession != nullptr && attackerSession->character.has_value())
    {
        return std::max<std::uint16_t>(
            attackerSession->character->parameters.mainSkillLevel, 1U);
    }
    return std::nullopt;
}

[[nodiscard]] bool IsNotoriousAttacker(
    MobRegistry&        mobs,
    const std::uint32_t attackerActorId)
{
    const MobState* attacker = mobs.Get(attackerActorId);
    return attacker != nullptr && attacker->isNotorious;
}

// Sanguine Rite holds a cast against damage interrupts.
[[nodiscard]] bool HasSanguineRite(
    const StatusEffectContainer& effects,
    const std::uint64_t          nowMillis)
{
    return effects.HasActiveStatus(static_cast<std::uint32_t>(bahamut::StatusEffect::SanguineRite), nowMillis) ||
           effects.HasActiveStatus(static_cast<std::uint32_t>(bahamut::StatusEffect::SanguineRite2), nowMillis) ||
           effects.HasActiveStatus(static_cast<std::uint32_t>(bahamut::StatusEffect::SanguineRite3), nowMillis);
}

// The row runs from the caster to itself and carries the interrupted spell id.
void AppendInterruptText(
    std::vector<protocol::SubPacket>& sends,
    const std::uint32_t               casterActorId,
    const std::uint32_t               interruptedCommandId,
    const std::uint32_t               animationId,
    const std::uint16_t               textId)
{
    protocol::map::CommandResult row;
    row.targetId          = casterActorId;
    row.worldMasterTextId = textId;
    row.param             = 0U;
    row.hitNum            = 1U;
    // The registry validates command ids before narrowing to the wire field.
    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildCommandResultX01Packet(
            casterActorId,
            animationId,
            static_cast<std::uint16_t>(interruptedCommandId),
            row);
    if (packet.has_value())
    {
        sends.push_back(std::move(*packet));
    }
}

// For player casters, damage landing at any point of the cast rolls the
// candidate rate and, on success, interrupts the state machine with the
// interrupt message.
void TryInterruptPlayerCastFromDamage(
    MapSession&                       session,
    MobRegistry&                      mobs,
    MapSessionContainer&              sessions,
    const std::uint32_t               attackerActorId,
    const std::uint32_t               damageDealt,
    const std::uint64_t               nowMillis,
    std::vector<protocol::SubPacket>& sends,
    const bool                        wasCrit)
{
    if (!session.character.has_value() || damageDealt == 0U)
    {
        return;
    }
    BattleCommandStateMachine& stateMachine = session.activeBattleCommand;
    if (stateMachine.CurrentState() != BattleCommandState::Casting ||
        stateMachine.CurrentRequest().commandType != BattleCommandType::Magic)
    {
        return;
    }
    if (nowMillis < stateMachine.CastStartedAt() ||
        HasSanguineRite(session.statusEffects, nowMillis))
    {
        return;
    }
    const std::optional<std::uint16_t> attackerLevel =
        ResolveAttackerCombatLevel(mobs, sessions, attackerActorId);
    if (!attackerLevel.has_value())
    {
        return;
    }
    const CharacterCore& character = *session.character;
    double               critBonus = wasCrit ? kSpellInterruptCritBonusRate : 0.0;
    const double         rate      = CalculateSpellInterruptRate(
                                         *attackerLevel,
                                         std::max<std::uint16_t>(character.parameters.mainSkillLevel, 1U),
                                         std::max<std::uint32_t>(character.parameters.hpMax, 1U),
                                         damageDealt,
                                         static_cast<double>(character.parameters.attackMagicPotencyBonus),
                                         static_cast<double>(std::max<std::int32_t>(
                                             GetActorModifier(session, character.id, kSpellInterruptResistanceModifierId), 0)),
                                         IsNotoriousAttacker(mobs, attackerActorId)) +
                                     critBonus;
    if (!RollSpellInterrupt(rate, nowMillis, character.id, damageDealt))
    {
        return;
    }
    AppendPlayerCastClear(sends, character.id);
    AppendInterruptText(
        sends, character.id, stateMachine.CurrentRequest().commandId, kInterruptAnimationId, kSpellInterruptedTextId);
    stateMachine.Interrupt(nowMillis);
}

// A late stop update may re-anchor a cast during the network allowance.
// Movement still in progress interrupts even inside that allowance.
void InterruptPlayerCastOnMovement(
    MapSession&                       session,
    std::vector<protocol::SubPacket>& sends,
    const std::uint64_t               nowMillis)
{
    BattleCommandStateMachine& stateMachine = session.activeBattleCommand;
    if (!session.character.has_value() ||
        stateMachine.CurrentState() != BattleCommandState::Casting ||
        stateMachine.CurrentRequest().commandType != BattleCommandType::Magic)
    {
        return;
    }
    const CharacterPosition& position      = session.character->position;
    const std::uint64_t      castStartedAt = stateMachine.CastStartedAt();
    if (session.castAnchorStartedAt != castStartedAt)
    {
        session.castAnchorStartedAt = castStartedAt;
        session.castAnchorX         = position.x;
        session.castAnchorY         = position.y;
        session.castAnchorZ         = position.z;
        return;
    }
    const double dx = position.x - session.castAnchorX;
    const double dy = position.y - session.castAnchorY;
    const double dz = position.z - session.castAnchorZ;
    if (dx * dx + dy * dy + dz * dz <= kCastMovementTolerance * kCastMovementTolerance)
    {
        return;
    }
    if (session.moveState == 0U && nowMillis < castStartedAt + kCastMovementGraceMs)
    {
        session.castAnchorX = position.x;
        session.castAnchorY = position.y;
        session.castAnchorZ = position.z;
        return;
    }
    AppendPlayerCastClear(sends, session.character->id);
    AppendInterruptText(
        sends, session.character->id, stateMachine.CurrentRequest().commandId, kInterruptAnimationId, kSpellInterruptedTextId);
    stateMachine.Interrupt(nowMillis);
}

bool MapRuntime::ApplyLuaPlayerSetHp(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const std::uint32_t actorId =
        action.actorId == 0 ? status.characterId : action.actorId;
    MapSession* target = sessions_.FindSessionByCharacterId(actorId);
    if (target == nullptr && mobs_.Get(actorId) != nullptr)
    {
        // GM commands reach mobs through the player setHP surface; 0 kills.
        MapLuaRuntimeAction mobAction = action;
        mobAction.actorId             = actorId;
        return ApplyLuaContentActorSetHp(result, status, mobAction);
    }
    if (target == nullptr)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetHp");
        return false;
    }
    EventRuntimeResult setResult = SetActorHp(target->sessionId, action.hpValue);
    if (!setResult.Succeeded())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetHp");
        return false;
    }
    if (target->sessionId == status.sessionId)
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
    else
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            packet.header.targetId = target->sessionId;
        }
        AppendPendingSessionSends(target->sessionId, std::move(setResult.clientSends));
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerSetMaxHp(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    const std::uint32_t actorId =
        action.actorId == 0 ? status.characterId : action.actorId;
    MapSession* target = sessions_.FindSessionByCharacterId(actorId);
    if (target == nullptr)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetMaxHp");
        return false;
    }
    EventRuntimeResult setResult = SetActorMaxHp(target->sessionId, action.hpValue);
    if (!setResult.Succeeded())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetMaxHp");
        return false;
    }
    if (target->sessionId == status.sessionId)
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
    else
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            packet.header.targetId = target->sessionId;
        }
        AppendPendingSessionSends(target->sessionId, std::move(setResult.clientSends));
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerSetMp(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (mobs_.Get(action.actorId) != nullptr)
    {
        MobState& mob = mobs_.GetOrCreate(action.actorId);
        mob.mp        = std::min(action.mpValue, mob.mpMax);
        if (!AppendActorStateAtQuicklyForAll(result.clientSends, action.actorId))
        {
            SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetMp");
            return false;
        }
        return true;
    }
    MapSession* target = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetMp");
        return false;
    }
    EventRuntimeResult setResult = SetActorMp(target->sessionId, action.mpValue);
    if (!setResult.Succeeded())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetMp");
        return false;
    }
    if (target->sessionId == status.sessionId)
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
    else
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            packet.header.targetId = target->sessionId;
        }
        AppendPendingSessionSends(target->sessionId, std::move(setResult.clientSends));
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerSetMaxMp(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* target = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetMaxMp");
        return false;
    }
    EventRuntimeResult setResult = SetActorMaxMp(target->sessionId, action.mpValue);
    if (!setResult.Succeeded())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetMaxMp");
        return false;
    }
    if (target->sessionId == status.sessionId)
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
    else
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            packet.header.targetId = target->sessionId;
        }
        AppendPendingSessionSends(target->sessionId, std::move(setResult.clientSends));
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerSetTp(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    if (mobs_.Get(action.actorId) != nullptr)
    {
        MobState& mob = mobs_.GetOrCreate(action.actorId);
        mob.tp        = static_cast<std::uint16_t>(
            std::min<std::uint32_t>(action.tpValue, kTpCap));
        if (!AppendActorStateAtQuicklyForAll(result.clientSends, action.actorId))
        {
            SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetTp");
            return false;
        }
        return true;
    }
    MapSession* target = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetTp");
        return false;
    }
    EventRuntimeResult setResult = SetActorTp(target->sessionId, action.tpValue);
    if (!setResult.Succeeded())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerSetTp");
        return false;
    }
    if (target->sessionId == status.sessionId)
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            result.clientSends.push_back(std::move(packet));
        }
    }
    else
    {
        for (protocol::SubPacket& packet : setResult.clientSends)
        {
            packet.header.targetId = target->sessionId;
        }
        AppendPendingSessionSends(target->sessionId, std::move(setResult.clientSends));
    }
    return true;
}

void MapRuntime::SetRaiseItemDraw(std::function<double()> draw)
{
    raiseItemDraw_ = std::move(draw);
}

bool MapRuntime::ApplyLuaPlayerRaise(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    MapSession* target = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerRaise");
        return false;
    }
    // A Use request names its own target; GM raises stay unrestricted.
    if (status.scriptPath == "commands/client/ItemCommand")
    {
        const MapSession* source = sessions_.GetSession(status.sessionId);
        const TargetFind  targets(sessions_, mobs_, status.characterId);
        if (source == nullptr || action.actorId == status.characterId ||
            !targets.FindSingleTarget(status.characterId, { TargetRelation::Self, TargetLife::Alive }) ||
            !targets.FindSingleTarget(action.actorId, { TargetRelation::Friendly, TargetLife::Dead }) ||
            source->currentContentGroupId != target->currentContentGroupId ||
            std::ranges::find(source->knownPlayerActorIds, action.actorId) == source->knownPlayerActorIds.end() ||
            !ItemUseTargetInRange(*source, *target) ||
            // ReviveSession's refusals, checked here so a failed roll cannot consume on them.
            target->tonicMedicineRaisePending || HasHeldDeathLostStatusEffect(*target))
        {
            SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerRaise");
            return false;
        }
        // The item value is read as the success chance; no retail rate is established.
        // A failed roll still succeeds as an action, so the item is used up.
        if (action.raiseSuccessChance < 1.0)
        {
            const double draw = raiseItemDraw_ ? raiseItemDraw_() : std::uniform_real_distribution<double>(0.0, 1.0)(raiseItemRandom_);
            if (!(draw < action.raiseSuccessChance))
            {
                return true;
            }
        }
    }
    // Script-driven rescue revives in place; Return uses the warp-home path.
    MapPlayerReviveResult revive =
        ReviveSession(*target, false, false);
    if (!revive.Succeeded())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerRaise");
        return false;
    }
    for (protocol::SubPacket& packet : revive.clientSends)
    {
        result.clientSends.push_back(std::move(packet));
    }
    AppendMapScopedBackendSends(result, revive);
    for (bahamut::ipc::AnyMessage& request : revive.backendSends)
    {
        result.backendSends.push_back(std::move(request));
    }
    return true;
}

bool MapRuntime::ApplyLuaPlayerReturnHome(
    MapRuntimeResult&          result,
    const MapLuaRuntimeStatus& status,
    const MapLuaRuntimeAction& action)
{
    // The KO release: revive through the warp-home Return path.
    MapSession* target = sessions_.FindSessionByCharacterId(action.actorId);
    if (target == nullptr)
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerReturnHome");
        return false;
    }
    MapPlayerReviveResult returned = ReviveSession(*target, false, true);
    if (!returned.Succeeded())
    {
        SetLuaActionFailure(result, status, "failed to apply Lua runtime action PlayerReturnHome");
        return false;
    }
    for (protocol::SubPacket& packet : returned.clientSends)
    {
        result.clientSends.push_back(std::move(packet));
    }
    AppendMapScopedBackendSends(result, returned);
    for (bahamut::ipc::AnyMessage& request : returned.backendSends)
    {
        result.backendSends.push_back(std::move(request));
    }
    return true;
}

} // namespace bahamut::map
