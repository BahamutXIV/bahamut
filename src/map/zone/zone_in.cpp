#include "zone_in.h"

#include "actor/character_state.h"
#include "director/director_state.h"
#include "session_lifecycle.h"

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::uint16_t DestinationSpawnType(const MapSession& session)
{
    return session.character.has_value() ? session.character->destinationSpawnType : std::uint16_t{ 0 };
}

} // namespace

bool ZoneInPlan::Succeeded() const
{
    return error == ZoneInError::None;
}

bool ZoneInApplyResult::Succeeded() const
{
    return error == ZoneInApplyError::None;
}

ZoneInPlan PlanLoginZoneIn(const MapSession& session, const ZoneRegistry& zoneRegistry)
{
    return PlanZoneIn(session, zoneRegistry, ZoneInKind::Login, kLoginZoneInSpawnType);
}

ZoneInPlan PlanTransferZoneIn(const MapSession& session, const ZoneRegistry& zoneRegistry)
{
    return PlanZoneIn(session, zoneRegistry, ZoneInKind::Transfer, DestinationSpawnType(session));
}

ZoneInPlan PlanContentTransferZoneIn(
    const MapSession&   session,
    const ZoneRegistry& zoneRegistry)
{
    return PlanZoneIn(session, zoneRegistry, ZoneInKind::ContentTransfer, DestinationSpawnType(session));
}

ZoneInPlan PlanZoneIn(
    const MapSession&   session,
    const ZoneRegistry& zoneRegistry,
    ZoneInKind          kind,
    std::uint16_t       spawnType)
{
    ZoneInPlan plan;
    plan.kind                 = kind;
    plan.sessionId            = session.sessionId;
    plan.spawnType            = spawnType;
    plan.loginDirectorActorId = session.loginDirectorActorId;
    plan.loginDreamCode       = session.loginDreamCode;
    plan.speedProfile         = session.speedProfile;
    plan.speedMultiplier      = session.speedMultiplier;
    plan.netStatus            = PlayerNetStatus(session);
    plan.zoneChangeState      = session.nextZoneChangeState != 0
                                    ? session.nextZoneChangeState
                                    : kTransferZoneChangeState;

    if (!session.character.has_value())
    {
        plan.error = ZoneInError::MissingCharacter;
        return plan;
    }

    const CharacterCore& character       = *session.character;
    const std::uint32_t  effectiveZoneId = character.EffectiveZoneId();
    plan.characterId                     = character.id;
    plan.zoneId                          = effectiveZoneId;

    if (plan.loginDirectorActorId != 0)
    {
        const MapDirectorState* loginDirector = nullptr;
        for (const MapDirectorState& director : session.directors)
        {
            if (director.actorId == plan.loginDirectorActorId)
            {
                loginDirector = &director;
                break;
            }
        }

        if (loginDirector != nullptr && loginDirector->zoneId != 0 &&
            loginDirector->zoneId != effectiveZoneId)
        {
            // The client never receives a director bound to another zone, so a
            // kick naming it would answer an actor this bundle never spawned.
            plan.droppedLoginDirectorActorId = plan.loginDirectorActorId;
            plan.droppedLoginDirectorZoneId  = loginDirector->zoneId;
            plan.loginDirectorActorId        = 0;
        }
        else if (loginDirector == nullptr)
        {
            plan.loginDirectorActorId = 0;
        }
    }

    // A transfer into the current zone or the zone left last, public or private
    // area alike, takes the wipe-and-reload recipe; the plain recipe only
    // completes on a destination the client loads fresh.
    plan.residentGeometry =
        (character.currentZoneId == effectiveZoneId) ||
        (kind == ZoneInKind::Transfer && session.previousZoneId != 0 &&
         session.previousZoneId == effectiveZoneId);

    const ZoneDefinition* zone = zoneRegistry.GetZone(effectiveZoneId);
    if (zone == nullptr)
    {
        plan.error = ZoneInError::MissingZone;
        return plan;
    }

    plan.zoneName      = zone->zoneName;
    plan.zoneClassPath = zone->classPath;

    if (character.currentPrivateArea.has_value())
    {
        plan.areaKind        = ZoneAreaKind::PrivateArea;
        plan.privateArea     = character.currentPrivateArea;
        plan.privateAreaType = character.currentPrivateAreaType;
    }

    return plan;
}

ZoneInApplyResult ApplyZoneInPlan(MapSession& session, const ZoneInPlan& plan)
{
    if (!plan.Succeeded())
    {
        return { ZoneInApplyError::FailedPlan };
    }

    if (session.sessionId != plan.sessionId)
    {
        return { ZoneInApplyError::SessionMismatch };
    }

    if (!session.character.has_value())
    {
        return { ZoneInApplyError::MissingCharacter };
    }

    session.zoneId        = plan.zoneId;
    session.needsZoneIn   = false;
    session.updatesLocked = false;
    MoveCharacterToZone(session, plan.zoneId);
    session.character->destinationZoneId    = 0;
    session.character->destinationSpawnType = 0;
    session.nextZoneChangeState             = 0;

    return {};
}

} // namespace bahamut::map
