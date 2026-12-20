#include "map_session_container.h"
#include "session_lifecycle.h"

#include "actor/character_state.h"
#include "actor/script/script_actor_lookup.h"
#include "inventory/item_package.h"
#include "inventory/item_persistence.h"
#include "inventory/retainer_storage.h"
#include "protocol/game/c2s/0x0131_item_package_request.h"
#include "protocol/game/s2c/0x016d_inventory_begin_change.h"
#include "protocol/game/s2c/0x016e_inventory_end_change.h"
#include "retainer_meeting.h"
#include "session/session_handler_common.h"

#include <cstdint>
#include <optional>
#include <utility>

namespace bahamut::map
{

using session_detail::makeInvalidPacketPlan;

namespace
{

// Frames one retainer package: 0x016D UpdateStart, 0x0146 PackageStart (actor,
// real capacity, package), the item records and 0x016E UpdateEnd. Mode 2 drops
// whatever the client cached for the package.
// xivl-decomp:docs/net/retainer-item-storage.md, "Refresh and packet ordering".
// The owner's fetch is sent without it so consecutive package fetches do not
// erase one another; the refused empty snapshot keeps it.
[[nodiscard]] MapSessionPlan frameRetainerItemPackage(
    const MapSession&           requester,
    std::uint32_t               retainerActorId,
    const CharacterItemPackage& itemPackage,
    bool                        clearCachedPackage)
{
    MapSessionPlan                     plan;
    const ItemPackagePlan              view = BuildFullRetainerItemPackagePlan(retainerActorId, itemPackage);
    std::optional<protocol::SubPacket> beginChange =
        protocol::map::BuildInventoryBeginChangePacket(retainerActorId, clearCachedPackage);
    std::optional<protocol::SubPacket> endChange = protocol::map::BuildInventoryEndChangePacket(retainerActorId);
    if (!view.Succeeded() || !beginChange.has_value() || !endChange.has_value())
    {
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }

    plan.action = MapSessionAction::SendItemPackage;
    plan.zoneId = requester.zoneId;
    plan.clientSends.push_back(std::move(*beginChange));
    for (const ItemPackageEntry& entry : view.entries)
    {
        if (!entry.packet.has_value())
        {
            plan.error = MapSessionError::PacketBuildFailed;
            plan.clientSends.clear();
            return plan;
        }
        plan.clientSends.push_back(*entry.packet);
    }
    plan.clientSends.push_back(std::move(*endChange));
    return plan;
}

// The answer to a request for a retainer package the requester may not read: a
// framed empty snapshot at the package's real capacity. Silence would leave the
// client's cached rows in place, and a zero capacity cannot replace populated
// storage. An id that is not one of the retainer's packages is refused with
// nothing sent, since the client cannot hold it.
// xivl-decomp:docs/net/retainer-item-storage.md, "Silence versus a framed empty
// package".
[[nodiscard]] MapSessionPlan buildEmptyRetainerItemPackagePlan(
    const MapSession& requester,
    std::uint32_t     retainerActorId,
    std::uint16_t     packageId)
{
    if (!GetRetainerItemPackageCapacity(packageId).has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingItemPackage;
        return plan;
    }
    return frameRetainerItemPackage(requester, retainerActorId, CharacterItemPackage{ packageId, {} }, true);
}

// Serves the requester's summoned retainer packages from its stored rows. The
// wire package id is the storage package id (Normal 0, Bazaar 7, crystals and
// gil 99; the client's Lua packages 1, 100 and 8 less one). A retainer the
// character no longer holds is answered with an empty package, and any other
// package id with nothing sent.
[[nodiscard]] MapSessionPlan buildRetainerItemPackagePlan(
    const MapSession& requester,
    std::uint16_t     packageId)
{
    MapSessionPlan                      plan;
    const RetainerMeetingRetainerState& retainer = *requester.currentSpawnedRetainer;
    if (!GetRetainerItemPackageCapacity(packageId).has_value())
    {
        plan.error = MapSessionError::MissingItemPackage;
        return plan;
    }
    if (!requester.character.has_value() || retainer.ownerCharacterId != requester.character->id ||
        !CharacterOwnsRetainer(requester.character->id, retainer.retainerId))
    {
        return buildEmptyRetainerItemPackagePlan(requester, retainer.actorId, packageId);
    }

    const RetainerStorageLoadResult loaded = LoadRetainerStorage(retainer.retainerId);
    if (!loaded.Succeeded())
    {
        plan.error = loaded.error == CharacterRepositoryError::NotFound ? MapSessionError::MissingActor
                                                                        : MapSessionError::PacketBuildFailed;
        return plan;
    }
    const CharacterItemPackage* itemPackage = FindRetainerItemPackage(*loaded.storage, packageId);
    if (itemPackage == nullptr)
    {
        plan.error = MapSessionError::MissingItemPackage;
        return plan;
    }
    return frameRetainerItemPackage(requester, retainer.actorId, *itemPackage, false);
}

} // namespace

MapSessionPlan MapSessionContainer::ApplyItemPackageRequest(const protocol::SubPacket& subPacket)
{
    protocol::map::ItemPackageRequestPacketParseResult parsed =
        protocol::map::ParseItemPackageRequestPacket(subPacket);

    if (!parsed.Succeeded())
    {
        return makeInvalidPacketPlan();
    }

    std::uint32_t sessionId = subPacket.header.sourceId;
    auto          found     = sessions_.find(sessionId);
    if (found == sessions_.end())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingSession;
        return plan;
    }

    if (!found->second.character.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingCharacter;
        return plan;
    }

    const CharacterCore& character = *found->second.character;
    const CharacterCore* owner     = &character;
    const auto           packageId = static_cast<std::uint16_t>(parsed.packet->packageId);
    if (found->second.currentSpawnedRetainer.has_value() && found->second.sentRetainerSpawn &&
        parsed.packet->actorId == found->second.currentSpawnedRetainer->actorId)
    {
        return buildRetainerItemPackagePlan(found->second, packageId);
    }
    // The zone's retainer actor, asked of by a session that has not summoned it.
    if (parsed.packet->actorId == MakeNpcActorId(found->second.zoneId, kRetainerActorNumber))
    {
        return buildEmptyRetainerItemPackagePlan(found->second, parsed.packet->actorId, packageId);
    }
    if (parsed.packet->actorId != character.id)
    {
        // Inspecting another player requests that actor's Bazaar package. Only
        // that read-only package (native id 7, the id the server numbers it by)
        // of a different player character in the caller's zone and area is served.
        const MapSession* seller = FindSessionByCharacterId(parsed.packet->actorId);
        const bool        bazaar = packageId == kCharacterItemPackageBazaar;
        if (!bazaar || seller == nullptr || seller == &found->second || !seller->character.has_value() ||
            seller->zoneId != found->second.zoneId ||
            seller->character->currentPrivateArea != character.currentPrivateArea ||
            seller->character->currentPrivateAreaType != character.currentPrivateAreaType)
        {
            MapSessionPlan plan;
            plan.error = MapSessionError::MissingActor;
            return plan;
        }
        owner = &*seller->character;
    }

    const CharacterItemPackage* itemPackage = FindCharacterItemPackage(*owner, packageId);
    if (itemPackage == nullptr)
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::MissingItemPackage;
        return plan;
    }

    ItemPackagePlan itemPackagePlan = BuildFullItemPackagePlan(owner->id, *itemPackage);
    if (!itemPackagePlan.Succeeded())
    {
        MapSessionPlan plan;
        plan.error = itemPackagePlan.error == ItemPackageError::UnknownPackage
                         ? MapSessionError::MissingItemPackage
                         : MapSessionError::PacketBuildFailed;
        return plan;
    }

    std::optional<protocol::SubPacket> beginChange =
        protocol::map::BuildInventoryBeginChangePacket(owner->id, true);
    std::optional<protocol::SubPacket> endChange =
        protocol::map::BuildInventoryEndChangePacket(owner->id);
    if (!beginChange.has_value() || !endChange.has_value())
    {
        MapSessionPlan plan;
        plan.error = MapSessionError::PacketBuildFailed;
        return plan;
    }

    MapSessionPlan plan;
    plan.action = MapSessionAction::SendItemPackage;
    plan.zoneId = found->second.zoneId;
    plan.clientSends.push_back(std::move(*beginChange));

    for (const ItemPackageEntry& entry : itemPackagePlan.entries)
    {
        if (!entry.packet.has_value())
        {
            plan.error = MapSessionError::PacketBuildFailed;
            plan.clientSends.clear();
            return plan;
        }

        plan.clientSends.push_back(*entry.packet);
    }

    plan.clientSends.push_back(std::move(*endChange));
    return plan;
}

} // namespace bahamut::map
