#include "map_runtime.h"

#include "battle/raise.h"
#include "content/content_state.h"
#include "data/enums/tribe.h"
#include "hash/murmur2.h"
#include "map_runtime_internal.h"
#include "map_runtime_movement.h"
#include "protocol/game/s2c/0x0134_set_actor_state.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"
#include "protocol/sub_packet.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::map
{

namespace
{

[[nodiscard]] std::uint8_t confirmationSenderSex(const std::uint8_t tribe)
{
    // data/enums/tribe.yaml names the supported female tribes.
    const TribeRecord* record = FindTribeRecord(static_cast<Tribe>(tribe));
    return record != nullptr && record->sex == "FEMALE" ? 1U : 0U;
}

[[nodiscard]] MapConfirmationOffer makeConfirmationOffer(
    const MapSession& target, const MapSession& sender, const std::uint32_t variation)
{
    MapConfirmationOffer offer;
    offer.variation             = variation;
    offer.senderActorId         = sender.character->id;
    offer.senderGeneration      = sender.registrationGeneration;
    offer.senderWorldGeneration = sender.worldRegistrationGeneration;
    offer.senderName            = sender.character->name;
    offer.senderSex             = confirmationSenderSex(sender.character->tribe);
    offer.offeredAtMillis       = CurrentMillisecondsUtc();
    offer.targetZoneId          = target.zoneId;
    offer.targetArrival         = target.zoneInArrivalCount;
    offer.targetPrivateArea     = target.character->currentPrivateArea;
    offer.targetPrivateAreaType = target.character->currentPrivateAreaType;
    offer.targetContentInstance = target.character->currentContentInstanceId;
    return offer;
}

[[nodiscard]] bool sameConfirmationArea(const MapSession& left, const MapSession& right)
{
    return left.zoneId == right.zoneId &&
           left.character->currentPrivateArea == right.character->currentPrivateArea &&
           left.character->currentPrivateAreaType == right.character->currentPrivateAreaType &&
           left.character->currentContentInstanceId == right.character->currentContentInstanceId;
}

[[nodiscard]] bool confirmationPartyMatches(const MapSession& session, const MapPartyState& party)
{
    return session.currentParty.has_value() && session.currentParty->groupId == party.groupId &&
           session.currentParty->ownerActorId == party.ownerActorId &&
           session.currentParty->memberActorIds == party.memberActorIds;
}

} // namespace

void MapRuntime::PublishConfirmationOffer(MapSession& session, const bool warp)
{
    if (!session.character.has_value())
    {
        return;
    }
    const auto&       pending = warp ? session.pendingWarpOffer : session.pendingRaiseOffer;
    const std::string prefix  = warp ? "playerWork.variableCommandConfirmWarp" : "playerWork.variableCommandConfirmRaise";
    using namespace protocol::map;
    // self-player property publication, LE scalars and NUL sender framing. Declared fields
    // and derived hashes: xivl-decomp:docs/net/confirm-work-publication.md.
    std::vector<SetActorPropertyValue> values{
        MakeSetActorPropertyUInt32(hash::MurmurHash2(prefix), pending ? pending->variation : 0U),
        MakeSetActorPropertyString(hash::MurmurHash2(prefix + "Sender"), pending ? pending->senderName : ""),
        // The sender may have zoned before acceptance, so the prompt uses its saved name.
        MakeSetActorPropertyUInt32(hash::MurmurHash2(prefix + "SenderByID"), 0U),
        MakeSetActorPropertyByte(hash::MurmurHash2(prefix + "SenderSex"), pending ? pending->senderSex : 0U)
    };
    if (warp)
    {
        values.push_back(MakeSetActorPropertyUInt32(hash::MurmurHash2(prefix + "Place"), pending ? pending->place : 0U));
    }
    if (auto packet = BuildSetActorPropertyValuesPacket(session.character->id,
                                                        warp ? "playerWork/confirmWarpCommand" : "playerWork/confirmRaiseCommand",
                                                        values))
    {
        packet->header.targetId = session.sessionId;
        std::vector<protocol::SubPacket> sends;
        sends.push_back(std::move(*packet));
        AppendPendingSessionSends(session.sessionId, std::move(sends));
    }
}

void MapRuntime::ClearConfirmationOffer(MapSession& session, const bool warp)
{
    auto& pending = warp ? session.pendingWarpOffer : session.pendingRaiseOffer;
    if (pending)
    {
        pending.reset();
        PublishConfirmationOffer(session, warp);
    }
}

bool MapRuntime::ConfirmationOfferValid(const MapSession& session, const MapConfirmationOffer& offer, const bool warp) const
{
    if (!session.character || session.pendingZoneTransferOrigin || session.needsZoneIn ||
        session.zoneId != offer.targetZoneId || session.zoneInArrivalCount != offer.targetArrival ||
        session.character->currentPrivateArea != offer.targetPrivateArea ||
        session.character->currentPrivateAreaType != offer.targetPrivateAreaType ||
        session.character->currentContentInstanceId != offer.targetContentInstance)
    {
        return false;
    }
    if (warp)
    {
        return session.playerState == PlayerLifeState::Normal && session.character->parameters.hp != 0U &&
               offer.party && confirmationPartyMatches(session, *offer.party);
    }
    const auto* sender = sessions_.FindSessionByCharacterId(offer.senderActorId);
    return sender && sender->character && sender->registrationGeneration == offer.senderGeneration &&
           sender->worldRegistrationGeneration == offer.senderWorldGeneration &&
           session.playerState == PlayerLifeState::KO && sender->playerState == PlayerLifeState::Normal &&
           sender->character->parameters.hp != 0U && !sender->pendingZoneTransferOrigin &&
           !sender->needsZoneIn && sameConfirmationArea(session, *sender);
}

void MapRuntime::ReconcileConfirmationOffers(MapSession& session, const std::uint64_t nowMillis)
{
    for (const bool warp : { false, true })
    {
        const auto& pending = warp ? session.pendingWarpOffer : session.pendingRaiseOffer;
        const auto  expired = [nowMillis](const MapConfirmationOffer& offer, const std::uint64_t timeout)
        {
            return timeout != 0U && nowMillis >= offer.offeredAtMillis && nowMillis - offer.offeredAtMillis >= timeout;
        };
        if (pending && (!ConfirmationOfferValid(session, *pending, warp) ||
                        expired(*pending, kConfirmationOfferTimeoutMillis)))
        {
            ClearConfirmationOffer(session, warp);
        }
    }
}

bool MapRuntime::OfferRaise(const std::uint32_t targetSessionId, const std::uint32_t senderActorId, const bool suppressPenalty)
{
    auto*       target = sessions_.GetSession(targetSessionId);
    const auto* sender = sessions_.FindSessionByCharacterId(senderActorId);
    if (!target || !target->character || !sender || !sender->character || sender == target ||
        target->playerState != PlayerLifeState::KO || sender->playerState != PlayerLifeState::Normal ||
        sender->character->parameters.hp == 0U || target->pendingZoneTransferOrigin || sender->pendingZoneTransferOrigin ||
        target->needsZoneIn || sender->needsZoneIn || !sameConfirmationArea(*target, *sender))
    {
        return false;
    }
    // Client variation domains: xivl-client-scripts:docs/confirm-prompt-client-contracts.md.
    target->nextRaiseOfferVariation = (target->nextRaiseOfferVariation + 1U) % 10000U;
    auto offer                      = makeConfirmationOffer(*target, *sender, 40000U + target->nextRaiseOfferVariation);
    offer.suppressRaisePenalty      = suppressPenalty;
    target->pendingRaiseOffer       = std::move(offer);
    PublishConfirmationOffer(*target, false);
    return true;
}

bool MapRuntime::CanReceivePartyTeleport(const MapSession& session, const std::uint32_t aetheryteId) const
{
    if (!session.character || session.playerState != PlayerLifeState::Normal || session.character->parameters.hp == 0U ||
        session.character->currentPrivateArea || session.character->currentPrivateAreaType != 0U ||
        session.character->currentContentInstanceId != 0U ||
        (session.character->actorState != protocol::map::kSetActorStatePassive &&
         session.character->actorState != protocol::map::kSetActorStateMounted) ||
        session.needsZoneIn ||
        session.pendingZoneTransferOrigin || session.tonicMedicineRaisePending || session.cleanseMedicinePending ||
        session.tonicMedicineSaving || session.friendlyProtectMedicineSaving || session.cleanseMedicineSaving ||
        std::find(session.character->unlockedAetherytes.begin(), session.character->unlockedAetherytes.end(), aetheryteId) ==
            session.character->unlockedAetherytes.end())
    {
        return false;
    }
    for (const auto mobId : mobs_.MobIds())
    {
        const auto* mob = mobs_.Get(mobId);
        if (mob && mob->enmity.EnmityForEntity(session.character->id).has_value())
        {
            return false;
        }
    }
    return true;
}

std::uint32_t MapRuntime::PublishPartyTeleportOffers(const MapSession& origin, const std::uint32_t aetheryteId)
{
    if (!origin.character || !origin.currentParty || origin.currentParty->groupId == 0U ||
        origin.playerState != PlayerLifeState::Normal || origin.character->parameters.hp == 0U ||
        std::find(origin.currentParty->memberActorIds.begin(), origin.currentParty->memberActorIds.end(), origin.character->id) ==
            origin.currentParty->memberActorIds.end() ||
        !aetheryteSpawns_.Lookup(aetheryteId) ||
        std::find(origin.character->unlockedAetherytes.begin(), origin.character->unlockedAetherytes.end(), aetheryteId) ==
            origin.character->unlockedAetherytes.end())
    {
        return 0U;
    }
    std::uint32_t count = 0U;
    for (const auto memberId : origin.currentParty->memberActorIds)
    {
        auto* target = sessions_.FindSessionByCharacterId(memberId);
        if (!target || memberId == origin.character->id || !target->character ||
            !confirmationPartyMatches(*target, *origin.currentParty) || !sameConfirmationArea(*target, origin) ||
            !CanReceivePartyTeleport(*target, aetheryteId))
        {
            continue;
        }
        // Nearby party eligibility uses the existing area-of-interest radius.
        const double dx = target->character->position.x - origin.character->position.x;
        const double dz = target->character->position.z - origin.character->position.z;
        if (dx * dx + dz * dz > kContentEntrantRadiusYalms * kContentEntrantRadiusYalms)
        {
            continue;
        }
        target->nextWarpOfferVariation = (target->nextWarpOfferVariation + 1U) % 10000U;
        auto offer                     = makeConfirmationOffer(*target, origin, 20000U + target->nextWarpOfferVariation);
        offer.place                    = aetheryteId;
        offer.party                    = origin.currentParty;
        target->pendingWarpOffer       = std::move(offer);
        PublishConfirmationOffer(*target, true);
        ++count;
    }
    return count;
}

std::uint32_t MapRuntime::OfferPartyTeleport(const std::uint32_t senderSessionId, const std::uint32_t aetheryteId)
{
    const auto* sender = sessions_.GetSession(senderSessionId);
    return sender && CanReceivePartyTeleport(*sender, aetheryteId) ? PublishPartyTeleportOffers(*sender, aetheryteId) : 0U;
}

MapRuntimeResult MapRuntime::ResolveConfirmationOffer(const std::uint32_t sessionId, const bool warp, const std::uint32_t variation, const std::uint32_t answer)
{
    MapRuntimeResult result;
    result.scope = CaptureMapSessionScope(sessions_, sessionId);
    ApplyConfirmationAnswer(result, sessionId, warp, variation, answer);
    return result;
}

void MapRuntime::ApplyConfirmationAnswer(MapRuntimeResult& result, const std::uint32_t sessionId, const bool warp, const std::uint32_t variation, const std::uint32_t answer)
{
    auto* target = sessions_.GetSession(sessionId);
    if (!target || !target->character)
    {
        return;
    }
    result.recipientScopes.try_emplace(sessionId, target->ipcScope);
    ReconcileConfirmationOffers(*target, CurrentMillisecondsUtc());
    const auto& pending = warp ? target->pendingWarpOffer : target->pendingRaiseOffer;
    // The wire contains variation and answer, never a client-selected sender or place.
    // xivl-client-scripts:docs/confirm-prompt-client-contracts.md, Answers and command submission.
    if (!pending || pending->variation != variation || (answer != 1U && answer != 2U))
    {
        return;
    }
    const MapConfirmationOffer offer = *pending;
    ClearConfirmationOffer(*target, warp);
    if (answer != 1U)
    {
        return;
    }
    if (!warp)
    {
        auto revived = ReviveSession(*target, offer.suppressRaisePenalty, false);
        if (revived.Succeeded())
        {
            target->raiseCommandLockUntilMs = CurrentMillisecondsUtc() + 7000U;
            result.clientSends.insert(result.clientSends.end(), std::make_move_iterator(revived.clientSends.begin()), std::make_move_iterator(revived.clientSends.end()));
            AppendMapScopedBackendSends(result, revived);
            result.backendSends.insert(result.backendSends.end(), std::make_move_iterator(revived.backendSends.begin()), std::make_move_iterator(revived.backendSends.end()));
        }
        return;
    }
    if (!CanReceivePartyTeleport(*target, offer.place))
    {
        return;
    }
    const auto* spawn = aetheryteSpawns_.Lookup(offer.place);
    if (!spawn)
    {
        return;
    }
    MapLuaRuntimeStatus status;
    status.sessionId   = sessionId;
    status.characterId = target->character->id;
    MapLuaRuntimeAction action;
    action.kind                   = MapLuaRuntimeActionKind::WorldManagerDoZoneChange;
    action.actorId                = target->character->id;
    action.destinationZoneId      = spawn->zoneId;
    action.destinationPosition    = spawn->position;
    action.hasDestinationPosition = true;
    action.spawnType              = 2U;
    // The initiator's teleport owns the debit. Recipients use the existing zone path.
    static_cast<void>(Movement().ApplyLuaWorldManagerZoneChange(result, status, action));
    return;
}

} // namespace bahamut::map
