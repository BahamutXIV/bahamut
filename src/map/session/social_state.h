#pragma once

#include "ipc/ipc_envelope.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::map
{

struct MapFriendlistEntry
{
    std::uint64_t                id = 0;
    std::string                  name;
    std::uint32_t                slot = 0;
    std::optional<std::uint32_t> targetCharacterId;
};

struct MapFriendPresenceRequest
{
    std::uint64_t                     requestId = 0;
    std::vector<MapFriendlistEntry>   entries;
    std::optional<MapFriendlistEntry> added;
    std::size_t                       offset = 0;
    bahamut::ipc::IpcScope            scope;
};

struct MapPartyState
{
    std::uint64_t              groupId      = 0;
    std::uint32_t              ownerActorId = 0;
    std::vector<std::uint32_t> memberActorIds;
    bool                       isLocalContentBoundary = false;
    // A projected roster needs a fresh group id after its composition changes.
    bool hasBeenProjected = false;
};

struct MapConfirmationOffer
{
    std::uint32_t                variation             = 0U;
    std::uint32_t                senderActorId         = 0U;
    std::uint64_t                senderGeneration      = 0U;
    std::uint64_t                senderWorldGeneration = 0U;
    std::string                  senderName;
    std::uint8_t                 senderSex            = 0U;
    std::uint32_t                place                = 0U;
    bool                         suppressRaisePenalty = false;
    std::uint64_t                offeredAtMillis      = 0U;
    std::uint32_t                targetZoneId         = 0U;
    std::size_t                  targetArrival        = 0U;
    std::optional<std::string>   targetPrivateArea;
    std::uint32_t                targetPrivateAreaType = 0U;
    std::uint64_t                targetContentInstance = 0U;
    std::optional<MapPartyState> party;
};

struct MapLinkshellOperation
{
    std::uint64_t operationId       = 0;
    std::uint64_t sessionGeneration = 0;
    std::uint32_t eventOwner        = 0;
    std::uint8_t  eventType         = 0;
    std::string   eventName;
    std::uint64_t coroutineId = 0;
};

} // namespace bahamut::map
