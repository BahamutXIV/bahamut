#pragma once

#include "actor/character_persistence.h"
#include "ipc.h"
#include "ipc/ipc_envelope.h"
#include "protocol/sub_packet.h"
#include "session/event_state.h"
#include "session/medicine_types.h"
#include "session/session_plan.h"
#include "session/session_types.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace bahamut::map
{

class MapSessionContainer;

enum class MapPacketProcessorError
{
    None,
    InvalidStream,
    UnsupportedPacket,
    InvalidPacket,
    MissingSession,
    CharacterLoadFailed,
    MissingZone,
    MissingCharacter,
    MissingActor,
    MissingItemPackage,
    AchievementProgressLoadFailed,
    SupportDeskSaveFailed,
    PacketBuildFailed
};

struct MapPacketProcessorEvent
{
    std::uint32_t                                sessionId           = 0;
    std::uint32_t                                zoneId              = 0;
    std::uint32_t                                languageCode        = 0;
    MapSessionAction                             action              = MapSessionAction::None;
    MapPersistenceBoundary                       persistenceBoundary = MapPersistenceBoundary::None;
    std::vector<MapRuntimeIntent>                runtimeIntents;
    std::optional<CharacterCore>                 persistenceCharacter;
    std::optional<std::uint32_t>                 playTimeLastUpdateSeconds;
    std::uint64_t                                positionPersistenceRegistrationGeneration = 0;
    std::uint64_t                                persistenceWorldRegistrationGeneration    = 0U;
    std::optional<TonicStatusValidationSnapshot> tonicStatusValidationSnapshot;
    bool                                         preserveCraftingFacilitySupport = false;
    bool                                         preserveWellFed                 = false;
    std::optional<MapSceneNotice>                sceneNotice;
};

struct MapPacketProcessorResult
{
    bahamut::ipc::IpcScope                 scope;
    std::vector<bahamut::ipc::IpcEnvelope> scopedBackendSends;
    MapPacketProcessorError                error      = MapPacketProcessorError::None;
    protocol::PacketParseError             parseError = protocol::PacketParseError::None;
    std::size_t                            bytesRead  = 0;
    std::vector<MapPacketProcessorEvent>   events;
    std::vector<bahamut::ipc::AnyMessage>  backendSends;
    std::vector<protocol::SubPacket>       clientSends;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] MapPacketProcessorResult WrapSessionPlan(
    std::uint32_t  sessionId,
    MapSessionPlan plan);

// Converts session errors, events, and sends through the shared backend dispatch tail.
[[nodiscard]] MapPacketProcessorResult ProcessMapBackendSubPacketStream(
    std::span<const std::uint8_t> bytes,
    MapSessionContainer&          registry,
    bool                          persistSupportTicket = false);

[[nodiscard]] MapPacketProcessorResult ProcessMapBackendSubPacket(
    const protocol::SubPacket& subPacket,
    MapSessionContainer&       registry,
    bool                       persistSupportTicket = false);

} // namespace bahamut::map
