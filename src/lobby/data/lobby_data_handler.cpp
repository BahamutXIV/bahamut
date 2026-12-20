#include "data/lobby_data_handler.h"
#include "data/world_session_key.h"

#include "log/log.h"
#include "packets/c2s/0x0004_select_character.h"
#include "settings.h"

#include "protocol/packet_route.h"
#include <chrono>

#include <iterator>
#include <utility>
#include <vector>

namespace bahamut::lobby
{
namespace
{

inline constexpr std::uint32_t    kDefaultWorldAdmissionExpirySeconds = 60;
inline constexpr std::string_view kWorldAdmissionExpirySecondsKey =
    "network.WORLD_ADMISSION_EXPIRY_SECONDS";

bool AppendResponsePackets(
    LobbyDataResponseBuildResult& destination,
    LobbyDataResponseBuildResult  source)
{
    if (!source.Succeeded())
    {
        destination.error = source.error;
        return false;
    }

    destination.packets.insert(
        destination.packets.end(),
        std::make_move_iterator(source.packets.begin()),
        std::make_move_iterator(source.packets.end()));
    return true;
}

LobbyDataHandlerResult MakeUnauthenticatedResult()
{
    LobbyDataHandlerResult result;
    result.error = LobbyError::MissingAuthenticatedSession;
    return result;
}

LobbyDataHandlerResult MakeQueryFailureResult(LobbyDataError dataError, db::DbStatus status)
{
    LobbyDataHandlerResult result;
    result.error     = LobbyError::QueryFailed;
    result.dataError = dataError;
    result.dbStatus  = status;
    return result;
}

LobbyDataHandlerResult MakePacketBuildFailureResult(LobbyDataResponseError responseError)
{
    LobbyDataHandlerResult result;
    result.error          = LobbyError::PacketBuildFailed;
    result.response.error = responseError;
    return result;
}

LobbyDataHandlerResult HandleGetCharactersPacket(
    const LobbyClientContext& context,
    std::uint32_t             timestamp)
{
    if (!context.IsAuthenticated())
    {
        return MakeUnauthenticatedResult();
    }

    WorldListResult worlds = GetActiveWorlds();
    if (!worlds.Succeeded())
    {
        return MakeQueryFailureResult(worlds.error, worlds.dbStatus);
    }

    ReservedNamesResult reservedNames = GetReservedNamesForUser(context.currentUserId);
    if (!reservedNames.Succeeded())
    {
        return MakeQueryFailureResult(reservedNames.error, reservedNames.dbStatus);
    }

    RetainerListResult retainers = GetRetainersForUser(context.currentUserId);
    if (!retainers.Succeeded())
    {
        return MakeQueryFailureResult(retainers.error, retainers.dbStatus);
    }

    CharacterListResult characters = GetCharactersForUser(context.currentUserId);
    if (!characters.Succeeded())
    {
        return MakeQueryFailureResult(characters.error, characters.dbStatus);
    }

    LobbyDataResponseBuildResult response;
    if (!AppendResponsePackets(response, BuildWorldListResponses(0, worlds.worlds, timestamp)) || !AppendResponsePackets(response, BuildImportListResponses(0, reservedNames.names, timestamp)) || !AppendResponsePackets(response, BuildRetainerListResponses(0, retainers.retainers, timestamp)) || !AppendResponsePackets(response, BuildCharacterListResponses(0, characters.characters, worlds.worlds, timestamp)))
    {
        return MakePacketBuildFailureResult(response.error);
    }

    LobbyDataHandlerResult result;
    result.response = std::move(response);
    return result;
}

LobbyDataHandlerResult HandleSelectCharacterPacket(
    const protocol::SubPacket& subPacket,
    const LobbyClientContext&  context,
    std::uint32_t              timestamp)
{
    if (!context.IsAuthenticated())
    {
        return MakeUnauthenticatedResult();
    }

    protocol::lobby::SelectCharacterPacketParseResult parsed =
        protocol::lobby::ParseSelectCharacterPacket(subPacket);
    if (!parsed.Succeeded())
    {
        LobbyDataHandlerResult result;
        result.error      = LobbyError::InvalidPacket;
        result.parseError = parsed.error;
        return result;
    }

    SelectedWorldEndpointResult endpoint =
        GetSelectedWorldEndpoint(context.currentUserId, parsed.packet->characterId);
    if (endpoint.error == LobbyDataError::NotFound)
    {
        LobbyDataResponseBuildResult response =
            BuildWorldUnavailableErrorResponse(parsed.packet->sequence, timestamp);
        if (!response.Succeeded())
        {
            return MakePacketBuildFailureResult(response.error);
        }

        LobbyDataHandlerResult result;
        result.dataError = endpoint.error;
        result.dbStatus  = endpoint.dbStatus;
        result.response  = std::move(response);
        return result;
    }

    if (!endpoint.Succeeded())
    {
        return MakeQueryFailureResult(endpoint.error, endpoint.dbStatus);
    }

    const std::uint32_t expirySeconds =
        settings::Contains(kWorldAdmissionExpirySecondsKey)
            ? settings::Get<std::uint32_t>(kWorldAdmissionExpirySecondsKey)
            : kDefaultWorldAdmissionExpirySeconds;
    if (expirySeconds == 0)
    {
        return MakeQueryFailureResult(
            LobbyDataError::QueryFailed,
            { db::DbError::InvalidConfig, "world admission expiry must be positive" });
    }

    WorldSessionKeyIssueResult admission = IssueWorldSessionKey(
        context.currentUserId,
        endpoint.endpoint.characterId,
        endpoint.endpoint.serverId,
        std::chrono::seconds(expirySeconds));
    if (!admission.Succeeded())
    {
        return MakeQueryFailureResult(LobbyDataError::QueryFailed, admission.dbStatus);
    }

    ShowInfoFmt(
        "session-key: issued characterId={} serverId={} channels=zone,chat expirySeconds={}",
        endpoint.endpoint.characterId,
        endpoint.endpoint.serverId,
        expirySeconds);

    LobbyDataResponseBuildResult response = BuildSelectCharacterConfirmResponse(
        parsed.packet->sequence,
        admission.credential,
        context.currentSessionToken,
        endpoint.endpoint,
        parsed.packet->ticket,
        timestamp);
    if (!response.Succeeded())
    {
        return MakePacketBuildFailureResult(response.error);
    }

    LobbyDataHandlerResult result;
    result.response = std::move(response);
    return result;
}

} // namespace

bool LobbyClientContext::IsAuthenticated() const
{
    return currentUserId != kInvalidAccountId && !currentSessionToken.empty();
}

bool LobbyClientContext::RequiresSecureEncryption() const
{
    return secureHandshakeAccepted && secureEncryptionRequired;
}

bool LobbyDataHandlerResult::Succeeded() const
{
    return error == LobbyError::None && response.Succeeded();
}

LobbyDataHandlerResult HandleLobbyDataPacket(
    const protocol::SubPacket& subPacket,
    const LobbyClientContext&  context,
    std::uint32_t              timestamp)
{
    switch (protocol::ClassifyLobbyClientPacket(subPacket))
    {
        case protocol::LobbyClientPacketKind::GetCharacters:
            return HandleGetCharactersPacket(context, timestamp);
        case protocol::LobbyClientPacketKind::SelectCharacter:
            return HandleSelectCharacterPacket(subPacket, context, timestamp);
        default:
            LobbyDataHandlerResult result;
            result.error = LobbyError::UnsupportedPacket;
            return result;
    }
}

} // namespace bahamut::lobby
