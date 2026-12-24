#include "map_runtime.h"

#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "map_runtime_internal.h"
#include "map_settings.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0197_chocobo_grade.h"
#include "protocol/game/s2c/0x0198_set_chocobo_name.h"
#include "protocol/game/s2c/0x0199_set_has_chocobo.h"
#include "protocol/game/s2c/0x01a0_set_current_mount_goobbue.h"
#include "protocol/game/s2c/0x01a1_vehicle_grade.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/sub_packet.h"
#include "utils/charutils.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::map
{

using runtime_detail::AppendEventPacket;
using runtime_detail::ChocoboLenderIssuance;
using runtime_detail::IsValidChocoboName;

namespace runtime_detail
{

// The SetChocoboName packet carries the name unpadded in a 0x20-byte UTF-16
// field and replaces any name of 16 bytes or more, so 15 bytes is the longest
// name the server can publish.
inline constexpr std::size_t kChocoboNameMaxBytes = 15U;

[[nodiscard]] bool IsValidChocoboName(std::string_view name)
{
    if (name.empty() || name.size() > kChocoboNameMaxBytes)
    {
        return false;
    }
    for (const unsigned char byte : name)
    {
        if (byte < 0x20U || byte == 0x7FU)
        {
            return false;
        }
    }
    return protocol::game::support::IsValidUtf8(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(name.data()), name.size()));
}

// Chocobo lender actor classes (bahamut.enpcClass in scripts/enum/enpc_class.lua)
// and the one company issuance each accepts.
inline constexpr std::uint32_t kIsleenActorClassId   = 1500006U;
inline constexpr std::uint32_t kFruhdhemActorClassId = 1500061U;
inline constexpr std::uint32_t kRururajiActorClassId = 1000840U;

[[nodiscard]] std::uint32_t ChocoboLenderIssuance(std::uint32_t actorClassId)
{
    switch (actorClassId)
    {
        case kIsleenActorClassId:
            return kStormChocoboIssuanceItemId;
        case kFruhdhemActorClassId:
            return kSerpentChocoboIssuanceItemId;
        case kRururajiActorClassId:
            return kFlameChocoboIssuanceItemId;
        default:
            return 0U;
    }
}

// Retail ride predicates do not expose the server combat policy.
constexpr std::uint16_t kMountRequiredActorState = protocol::map::kSetActorStatePassive;

bool CanPlayerMount(
    const MapSession& session, const ZoneRegistry& zones, const MobRegistry& mobs, const std::uint8_t mountState, const std::uint32_t nowSeconds)
{
    const CharacterCore& character = *session.character;
    if (mountState != kCharacterMountStateChocobo && mountState != kCharacterMountStateGoobbue)
    {
        return false;
    }
    // xivl-decomp:docs/net/chocobo-rental-state.md, Rental packet ownership.
    const bool            rental = mountState == kCharacterMountStateChocobo && character.chocobo.rentalExpireTime > nowSeconds;
    const bool            owned  = mountState == kCharacterMountStateChocobo
                                       ? character.chocobo.hasChocobo
                                       : character.chocobo.hasGoobbue;
    const ZoneDefinition* zone   = zones.GetZone(session.zoneId);
    // canFireDetail applies _canRideChocobo to both kinds:
    // xivl-client-scripts:docs/chocobo-mount-script-contracts.md, Ride command and judge.
    if ((!owned && !rental) || zone == nullptr || !zone->canRideChocobo ||
        character.actorState != kMountRequiredActorState || session.playerState != PlayerLifeState::Normal ||
        session.isAutoAttackEnabled || session.activeBattleCommand.IsBusy() || session.activeBattleCommand.IsExecuting())
    {
        return false;
    }
    // Use the same enmity predicate as native passive recovery.
    return !PlayerHasMobEnmity(session, mobs);
}

EventRuntimeResult ExpirePlayerRental(
    MapRuntime& runtime, MapSession& session, const ZoneRegistry& zones, const std::uint64_t nowSeconds)
{
    const auto expiry = session.character->chocobo.rentalExpireTime;
    if (expiry == 0U || nowSeconds < expiry)
    {
        return {};
    }
    if (session.character->chocobo.mountState != kCharacterMountStateChocobo)
    {
        session.character->chocobo.rentalExpireTime = 0;
        session.character->chocobo.rentalMinLeft    = 0;
        return {};
    }
    return DismountPlayer(runtime, session, false, zones.GetZone(session.zoneId) != nullptr);
}

EventRuntimeResult DismountPlayer(MapRuntime& runtime, MapSession& session, const bool keepRental, const bool sendMusic)
{
    if (!session.character || session.character->chocobo.mountState == kCharacterMountStateNone)
    {
        return {};
    }
    EventRuntimeResult result = runtime.SetPlayerMountState(session.sessionId, kCharacterMountStateNone, keepRental);
    if (!result.Succeeded())
    {
        return result;
    }
    if (session.character->actorState == protocol::map::kSetActorStateMounted)
    {
        EventRuntimeResult pose = runtime.ChangePlayerState(session.sessionId, protocol::map::kSetActorStatePassive);
        result.clientSends.insert(result.clientSends.end(), pose.clientSends.begin(), pose.clientSends.end());
        result.error = pose.error;
    }
    if (result.Succeeded() && sendMusic)
    {
        // The held music is the mount's, so the context is read without it.
        session.personalMusic.reset();
        EventRuntimeResult music = runtime.SetMusic(
            session.sessionId, session.character->id, runtime.CurrentContextMusic(session, session.zoneId), protocol::map::kSetMusicEffectFadeIn);
        result.clientSends.insert(result.clientSends.end(), music.clientSends.begin(), music.clientSends.end());
        result.error = music.error;
    }
    if (result.Succeeded())
    {
        session.personalMusic.reset();
    }
    return result;
}

} // namespace runtime_detail

EventRuntimeResult MapRuntime::SetChocoboName(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view name)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetChocoboNamePacket(actorId, name);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetHasChocobo(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    bool          hasChocobo)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetHasChocoboPacket(actorId, hasChocobo);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetHasGoobbue(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    bool          hasGoobbue)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildVehicleGradePacket(actorId, hasGoobbue);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetCurrentMountChocobo(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint8_t  chocoboAppearance,
    std::uint32_t rentalExpireTime,
    std::uint8_t  rentalMinutesLeft)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildChocoboGradePacket(
            actorId,
            chocoboAppearance,
            rentalExpireTime,
            rentalMinutesLeft);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::SetCurrentMountGoobbue(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint8_t  appearanceId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveEventTargetSession(sessions_, sessionId, actorId, result);
    if (session == nullptr)
    {
        return result;
    }

    std::optional<protocol::SubPacket> packet =
        protocol::map::BuildSetCurrentMountGoobbuePacket(actorId, appearanceId);
    AppendEventPacket(result, std::move(packet));
    return result;
}

EventRuntimeResult MapRuntime::GrantChocobo(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::uint8_t     appearanceId,
    std::string_view name)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (actorId == 0 || actorId != session->character->id)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    CharacterSaveResult saveResult =
        bahamut::map::GrantChocobo(actorId, appearanceId, name);
    if (!saveResult.Succeeded())
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saveResult.error;
        return result;
    }

    CharacterCore& character            = *session->character;
    character.chocobo.hasChocobo        = true;
    character.chocobo.chocoboAppearance = appearanceId;
    character.chocobo.chocoboName       = std::string(name);

    std::optional<protocol::SubPacket> namePacket =
        protocol::map::BuildSetChocoboNamePacket(actorId, name);
    std::optional<protocol::SubPacket> hasChocoboPacket =
        protocol::map::BuildSetHasChocoboPacket(actorId, true);
    if (!namePacket.has_value() || !hasChocoboPacket.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    result.clientSends.push_back(std::move(*namePacket));
    result.clientSends.push_back(std::move(*hasChocoboPacket));
    return result;
}

ChocoboIssuanceResult MapRuntime::IssueChocobo(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::uint32_t    issuanceItemId,
    std::uint8_t     appearanceId,
    std::string_view name)
{
    const OperationScope  operation(*this);
    ChocoboIssuanceResult result;
    MapSession*           session = sessions_.GetSession(sessionId);
    if (session == nullptr || !session->character || actorId == 0 || actorId != session->character->id ||
        outerGenericVars_ || luaRuntime_ == nullptr)
    {
        result.error = ChocoboIssuanceError::Unavailable;
        return result;
    }
    if (!IsChocoboIssuanceItemId(issuanceItemId))
    {
        result.error = ChocoboIssuanceError::InvalidIssuance;
        return result;
    }
    if (!IsValidChocoboName(name))
    {
        result.error = ChocoboIssuanceError::InvalidName;
        return result;
    }
    if (session->character->chocobo.hasChocobo)
    {
        result.error = ChocoboIssuanceError::AlreadyOwned;
        return result;
    }
    if (!AirshipInventoryReady(*session) || chocoboIssuanceRecoveries_.contains(actorId))
    {
        result.error = ChocoboIssuanceError::Unavailable;
        return result;
    }

    InventoryOperation whistle;
    whistle.kind      = InventoryOperationKind::AddItem;
    whistle.packageId = kCharacterItemPackageKeyItems;
    whistle.itemId    = kChocoboWhistleItemId;
    whistle.quantity  = 1;
    whistle.quality   = 1;
    if (const std::optional<MapLuaItemEntry> catalog = luaRuntime_->FindItemData(kChocoboWhistleItemId))
    {
        whistle.maxStack    = catalog->maxStack;
        whistle.isRare      = catalog->isRare;
        whistle.isExclusive = catalog->isExclusive;
    }

    CharacterCore            copy = *session->character;
    InventoryOperationResult pending =
        ApplyChocoboIssuanceTransaction(copy, actorId, issuanceItemId, whistle);
    if (!pending.Succeeded())
    {
        result.error = pending.error == InventoryOperationError::InsufficientResource
                           ? ChocoboIssuanceError::MissingIssuance
                       : pending.error == InventoryOperationError::Full
                           ? ChocoboIssuanceError::InventoryFull
                           : ChocoboIssuanceError::Unavailable;
        return result;
    }

    // Build every packet before the write so a saved outcome cannot fail
    // to publish.
    std::optional<protocol::SubPacket> namePacket =
        protocol::map::BuildSetChocoboNamePacket(actorId, name);
    std::optional<protocol::SubPacket> hasChocoboPacket =
        protocol::map::BuildSetHasChocoboPacket(actorId, true);
    if (!namePacket.has_value() || !hasChocoboPacket.has_value())
    {
        result.error = ChocoboIssuanceError::Unavailable;
        return result;
    }

    const NormalInventoryOwner       owner(*session);
    const CharacterTransactionResult saved = RunCharacterTransaction(
        copy.id,
        [&]() -> CharacterSaveResult
        {
            CharacterSaveResult written = WriteItemChangesInCurrentTransaction(copy.id, pending.stateChanges);
            if (!written.Succeeded())
            {
                return written;
            }
            CharacterSaveResult granted =
                bahamut::map::GrantChocobo(copy.id, appearanceId, name);
            granted.rowsAffected += written.rowsAffected;
            return granted;
        });
    session = owner.Find(sessions_);
    if (session == nullptr)
    {
        result.error = ChocoboIssuanceError::Unavailable;
        return result;
    }
    if (saved.outcome == InventorySaveResult::Saved)
    {
        CharacterCore& live = *session->character;
        ApplyAirshipInventory(live, copy, 0);
        live.chocobo.hasChocobo        = true;
        live.chocobo.chocoboAppearance = appearanceId;
        live.chocobo.chocoboName       = std::string(name);
        result.clientSends             = std::move(pending.clientSends);
        result.clientSends.push_back(std::move(*namePacket));
        result.clientSends.push_back(std::move(*hasChocoboPacket));
        return result;
    }
    // A lost save reply is not a rollback. Live state keeps the old rows and
    // TickInventoryReload applies whichever outcome was saved.
    if (saved.outcome == InventorySaveResult::Unknown)
    {
        RequireInventoryReload(*session, copy);
        chocoboIssuanceRecoveries_[actorId] = owner.generation;
        result.error                        = ChocoboIssuanceError::Unknown;
        return result;
    }
    result.error = ChocoboIssuanceError::PersistenceFailed;
    return result;
}

MapLuaChocoboIssuanceHandler MapRuntime::MakeChocoboIssuanceHandlerForSession(
    MapRuntimeResult& result, const MapSession& source, std::uint32_t eventOwner)
{
    const auto id              = source.sessionId;
    const auto generation      = source.registrationGeneration;
    const auto worldGeneration = source.worldRegistrationGeneration;
    const auto characterId     = source.character ? source.character->id : 0U;
    const auto eventName       = source.currentEventName;
    const auto eventType       = source.currentEventType;
    return [this, &result, id, generation, worldGeneration, characterId, eventOwner, eventName, eventType](
               const MapLuaChocoboIssuanceRequest& request)
    {
        MapLuaChocoboIssuanceResult outcome;
        const MapSession*           live = sessions_.GetSession(id);
        if (live == nullptr || !live->character || live->registrationGeneration != generation ||
            live->worldRegistrationGeneration != worldGeneration || live->character->id != characterId ||
            request.actorId != characterId || eventOwner == 0 || live->currentEventOwner != eventOwner ||
            live->currentEventName != eventName || live->currentEventType != eventType)
        {
            outcome.error = std::string(ToString(ChocoboIssuanceError::Unavailable));
            return outcome;
        }
        // The event owner is the lender NPC; it accepts only its own company issuance.
        const ScriptActorLookupEntry* lender =
            scriptActorLookup_ == nullptr ? nullptr : scriptActorLookup_->FindByActorId(live->currentEventOwner);
        const std::uint32_t accepted = lender == nullptr ? 0U : ChocoboLenderIssuance(lender->spawn.actorClassId);
        if (accepted == 0U || accepted != request.issuanceItemId)
        {
            outcome.error = std::string(ToString(ChocoboIssuanceError::WrongLender));
            return outcome;
        }
        ChocoboIssuanceResult issued =
            IssueChocobo(id, request.actorId, request.issuanceItemId, request.appearanceId, request.name);
        if (!issued.Succeeded())
        {
            outcome.error = std::string(ToString(issued.error));
            return outcome;
        }
        result.clientSends.insert(
            result.clientSends.end(),
            std::make_move_iterator(issued.clientSends.begin()),
            std::make_move_iterator(issued.clientSends.end()));
        outcome.applied = true;
        return outcome;
    };
}

EventRuntimeResult MapRuntime::SetChocoboAppearance(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint8_t  appearanceId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (actorId == 0 || actorId != session->character->id)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    CharacterSaveResult saveResult =
        bahamut::map::SetChocoboAppearance(actorId, appearanceId);
    if (!saveResult.Succeeded())
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saveResult.error;
        return result;
    }

    session->character->chocobo.chocoboAppearance = appearanceId;
    return result;
}

EventRuntimeResult MapRuntime::SetCompanion(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint32_t actorClassId)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (actorId == 0 || actorId != session->character->id)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    CharacterCore&     character = *session->character;
    const std::uint8_t skin      = actorClassId >= kSnpcCompanionClassBase
                                       ? static_cast<std::uint8_t>(actorClassId - kSnpcCompanionClassBase)
                                       : 0U;
    // Personality is the 1..9 race/sex code the preset already carries in
    // actor_class_graphic.base, so every reader gets it from one place.
    const CharacterAppearance* graphicRow =
        LookupBattleNpcAppearance(kSnpcCompanionClassBase + skin);
    std::uint8_t personality = kSnpcCompanionPersonalityFirst;
    if (graphicRow != nullptr && graphicRow->baseId >= kSnpcCompanionPersonalityFirst &&
        graphicRow->baseId <= kSnpcCompanionPersonalityLast)
    {
        personality = static_cast<std::uint8_t>(graphicRow->baseId);
    }

    CharacterSaveResult saveResult = bahamut::map::SetCompanion(
        actorId,
        skin,
        personality,
        character.companion.coordinate,
        character.companion.nickname);
    if (!saveResult.Succeeded())
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saveResult.error;
        return result;
    }

    character.companion.skin        = skin;
    character.companion.personality = personality;
    return result;
}

EventRuntimeResult MapRuntime::SetCompanionNickname(
    std::uint32_t    sessionId,
    std::uint32_t    actorId,
    std::string_view nickname)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (actorId == 0 || actorId != session->character->id)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    CharacterCore& character = *session->character;

    CharacterSaveResult saveResult = bahamut::map::SetCompanion(
        actorId,
        character.companion.skin,
        character.companion.personality,
        character.companion.coordinate,
        nickname);
    if (!saveResult.Succeeded())
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saveResult.error;
        return result;
    }

    character.companion.nickname = std::string(nickname);
    return result;
}

CharacterSaveResult StartChocoboRental(
    CharacterCore& character, std::uint8_t rentalMinutes, std::uint32_t nowSeconds)
{
    const std::uint64_t expiration =
        static_cast<std::uint64_t>(nowSeconds) + static_cast<std::uint64_t>(rentalMinutes) * 60U;
    const std::uint32_t expiry = static_cast<std::uint32_t>(
        std::min(expiration, static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max())));
    // The lender queues this save before its gil debit: a failed save stops the
    // event before any fee, and a failed debit restores the prior expiry.
    CharacterSaveResult saved = SaveChocoboRental(character.id, expiry);
    if (saved.Succeeded())
    {
        character.chocobo.rentalExpireTime = expiry;
        character.chocobo.RefreshRental(nowSeconds);
    }
    return saved;
}

EventRuntimeResult MapRuntime::StartChocoboRental(
    std::uint32_t sessionId,
    std::uint32_t actorId,
    std::uint8_t  rentalMinutes)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    if (actorId == 0 || actorId != session->character->id || rentalMinutes == 0)
    {
        result.error = EventRuntimeError::MissingEventTarget;
        return result;
    }

    const CharacterSaveResult saved =
        bahamut::map::StartChocoboRental(*session->character, rentalMinutes, CurrentSecondsUtc());
    if (!saved.Succeeded())
    {
        result.error                    = EventRuntimeError::CharacterRepositoryFailed;
        result.characterRepositoryError = saved.error;
    }
    return result;
}

EventRuntimeResult MapRuntime::SetPlayerMountState(
    std::uint32_t sessionId,
    std::uint8_t  mountState,
    const bool    keepRental)
{
    EventRuntimeResult result;
    MapSession*        session = ResolveSessionCharacter(sessions_, sessionId, result);
    if (session == nullptr)
    {
        return result;
    }

    CharacterCore&     character     = *session->character;
    const std::uint8_t oldMountState = character.chocobo.mountState;
    CharacterChocobo   current       = character.chocobo;
    current.RefreshRental(CurrentSecondsUtc());
    const bool expired = character.chocobo.rentalExpireTime != 0U && current.rentalExpireTime == 0U;
    if (expired && mountState == kCharacterMountStateChocobo && !character.chocobo.hasChocobo)
    {
        const CharacterSaveResult saved = SaveChocoboRental(character.id, 0U);
        if (!saved.Succeeded())
        {
            result.error                    = EventRuntimeError::CharacterRepositoryFailed;
            result.characterRepositoryError = saved.error;
            return result;
        }
        character.chocobo.rentalExpireTime = 0U;
        character.chocobo.rentalMinLeft    = 0U;
        result.error                       = EventRuntimeError::MissingEventTarget;
        return result;
    }
    const bool rental = mountState == kCharacterMountStateChocobo && current.rentalExpireTime != 0U;
    // xivl-decomp:docs/net/chocobo-rental-state.md: dismount hides the timer;
    // rental data belongs only to the Chocobo appearance packet.
    const bool          clearRental      = (mountState == kCharacterMountStateNone && oldMountState == kCharacterMountStateChocobo && !keepRental) ||
                                           (mountState != kCharacterMountStateNone && !rental);
    const std::uint32_t rentalExpireTime = clearRental ? 0U : current.rentalExpireTime;
    const std::uint8_t  rentalMinLeft    = clearRental ? 0U : current.rentalMinLeft;

    std::optional<protocol::SubPacket> entitlementPacket;
    std::optional<protocol::SubPacket> appearancePacket;
    bool                               needsEntitlementPacket = false;
    bool                               needsAppearancePacket  = false;
    if (mountState == kCharacterMountStateChocobo)
    {
        if (!character.chocobo.hasChocobo)
        {
            needsEntitlementPacket = true;
            entitlementPacket      = protocol::map::BuildSetHasChocoboPacket(character.id, true);
        }
        needsAppearancePacket = true;
        // The client drops the rental timer unless the grade is 0.
        appearancePacket = protocol::map::BuildChocoboGradePacket(
            character.id,
            rentalExpireTime != 0U ? std::uint8_t{ 0 } : character.chocobo.chocoboAppearance.value_or(0),
            rentalExpireTime,
            rentalMinLeft);
    }
    else if (mountState == kCharacterMountStateGoobbue)
    {
        if (!character.chocobo.hasGoobbue)
        {
            needsEntitlementPacket = true;
            entitlementPacket      = protocol::map::BuildVehicleGradePacket(character.id, true);
        }
        needsAppearancePacket = true;
        appearancePacket      = protocol::map::BuildSetCurrentMountGoobbuePacket(character.id, 1);
    }
    else if (mountState == 0 && oldMountState == kCharacterMountStateChocobo && !character.chocobo.hasChocobo)
    {
        needsEntitlementPacket = true;
        entitlementPacket      = protocol::map::BuildSetHasChocoboPacket(character.id, false);
    }
    else if (mountState == 0 && oldMountState == kCharacterMountStateGoobbue && !character.chocobo.hasGoobbue)
    {
        needsEntitlementPacket = true;
        entitlementPacket      = protocol::map::BuildVehicleGradePacket(character.id, false);
    }

    auto profile = ConfiguredPlayerSpeedProfile(
        mountState == kCharacterMountStateNone ? ActiveMapSettings().baseSpeed : ActiveMapSettings().mountSpeed);
    profile.absoluteSpeed = session->speedProfile.absoluteSpeed;
    const auto speed      = ProjectPlayerSpeedProfile(
        profile, StatusPlayerSpeedMultiplier(character, session->speedMultiplier));
    auto speedPacket = protocol::map::BuildSetActorSpeedPacket(
        character.id, speed.stop, speed.walk, speed.run, speed.active);

    if (!speedPacket.has_value())
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }
    if ((needsEntitlementPacket && !entitlementPacket.has_value()) || (needsAppearancePacket && !appearancePacket.has_value()))
    {
        result.error = EventRuntimeError::PacketBuildFailed;
        return result;
    }

    if (character.chocobo.rentalExpireTime != rentalExpireTime)
    {
        const CharacterSaveResult saved = SaveChocoboRental(character.id, rentalExpireTime);
        // An expired timestamp cannot restore a rental after a failed cleanup.
        if (!saved.Succeeded() && !expired)
        {
            result.error                    = EventRuntimeError::CharacterRepositoryFailed;
            result.characterRepositoryError = saved.error;
            return result;
        }
    }

    session->speedProfile              = profile;
    character.chocobo.mountState       = mountState;
    character.chocobo.rentalExpireTime = rentalExpireTime;
    character.chocobo.rentalMinLeft    = rentalMinLeft;
    if (entitlementPacket.has_value())
    {
        result.clientSends.push_back(std::move(*entitlementPacket));
    }
    if (appearancePacket.has_value())
    {
        result.clientSends.push_back(std::move(*appearancePacket));
    }
    result.clientSends.push_back(std::move(*speedPacket));
    return result;
}

} // namespace bahamut::map
