#pragma once

#include "character/chara_make_handler.h"
#include "data/lobby_data.h"
#include "protocol/sub_packet.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::lobby
{

// 13001 is the 1.x client's generic lobby error text-id; the detail message
// is server-supplied. kExpiredSessionErrorCode in session/session_auth.h
// reuses the same fixed text-id for a different condition - both are pinned
// to the frozen client, so they are documented rather than merged.
inline constexpr std::uint32_t    kWorldUnavailableErrorCode = 13001;
inline constexpr std::string_view kWorldUnavailableErrorMessage =
    "World Does not exist or is inactive.";
inline constexpr std::uint32_t kCharacterNameTakenErrorCode = 1003;
inline constexpr std::uint32_t kCharacterNameTakenTextId    = 13005;
// CALIBRATION: no retail error code for an invalid name is known. 1003 gets the
// client's own name refusal. A code that raises text row 13004 instead blacks out
// the name screen background on a recompiled build of the client.
// xivl-decomp:docs/net/lobby-reply-error-classification.md
inline constexpr std::uint32_t kCharacterNameInvalidErrorCode = 1003;
inline constexpr std::uint32_t kCharacterNameInvalidTextId    = 13004;

enum class LobbyDataResponseError
{
    None,
    PacketBuildFailed
};

struct LobbyDataResponseBuildResult
{
    LobbyDataResponseError           error = LobbyDataResponseError::None;
    std::vector<protocol::SubPacket> packets;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] LobbyDataResponseBuildResult BuildWorldListResponses(
    std::uint64_t                   sequence,
    std::span<const WorldListEntry> worlds,
    std::uint32_t                   timestamp = 0);

[[nodiscard]] LobbyDataResponseBuildResult BuildCharacterListResponses(
    std::uint64_t                       sequence,
    std::span<const CharacterListEntry> characters,
    std::span<const WorldListEntry>     worlds,
    std::uint32_t                       timestamp = 0);

[[nodiscard]] LobbyDataResponseBuildResult BuildImportListResponses(
    std::uint64_t                sequence,
    std::span<const std::string> names,
    std::uint32_t                timestamp = 0);

[[nodiscard]] LobbyDataResponseBuildResult BuildRetainerListResponses(
    std::uint64_t                      sequence,
    std::span<const RetainerListEntry> retainers,
    std::uint32_t                      timestamp = 0);

[[nodiscard]] LobbyDataResponseBuildResult BuildWorldUnavailableErrorResponse(
    std::uint64_t sequence,
    std::uint32_t timestamp = 0);

[[nodiscard]] LobbyDataResponseBuildResult BuildCharaMakeMutationResponse(
    const LobbyCharaMakeCommand&        command,
    const LobbyCharaMakeMutationResult& mutation,
    std::uint32_t                       timestamp = 0);

[[nodiscard]] LobbyDataResponseBuildResult BuildSelectCharacterConfirmResponse(
    std::uint64_t                sequence,
    std::uint32_t                admissionCredential,
    std::string_view             sessionToken,
    const SelectedWorldEndpoint& endpoint,
    std::uint64_t                selectCharacterTicket,
    std::uint32_t                timestamp = 0);

} // namespace bahamut::lobby
