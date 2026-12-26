#include "lobby_client_session.h"

#include "character/character_creator_utils.h"
#include "protocol/packet_route.h"

#include <optional>
#include <utility>

namespace bahamut::lobby
{
namespace
{

LobbyClientSessionResult MakeUnsupportedPacketResult()
{
    LobbyClientSessionResult result;
    result.error = LobbyError::UnsupportedPacket;
    return result;
}

LobbyCharaMakeMutationError ToMutationError(
    LobbyCharaMakeQueryError    error,
    LobbyCharaMakeMutationError notFoundError)
{
    switch (error)
    {
        case LobbyCharaMakeQueryError::None:
            return LobbyCharaMakeMutationError::None;
        case LobbyCharaMakeQueryError::NotFound:
            return notFoundError;
        case LobbyCharaMakeQueryError::NameTaken:
            return LobbyCharaMakeMutationError::NameTaken;
        case LobbyCharaMakeQueryError::CharacterLimitReached:
            return LobbyCharaMakeMutationError::CharacterLimitReached;
        case LobbyCharaMakeQueryError::QueryFailed:
            return LobbyCharaMakeMutationError::QueryFailed;
        case LobbyCharaMakeQueryError::InvalidRow:
            return LobbyCharaMakeMutationError::InvalidRow;
        case LobbyCharaMakeQueryError::TransactionFailed:
            return LobbyCharaMakeMutationError::QueryFailed;
    }

    return LobbyCharaMakeMutationError::QueryFailed;
}

LobbyCharaMakeMutationResult MakeMutationFailure(
    LobbyCharaMakeMutationError error,
    db::DbStatus                status = {})
{
    LobbyCharaMakeMutationResult result;
    result.error    = error;
    result.dbStatus = std::move(status);
    return result;
}

bool ShouldDeferCharacterModifyResponse(LobbyCharaMakeMutationError error)
{
    return error == LobbyCharaMakeMutationError::UnsupportedCommand || error == LobbyCharaMakeMutationError::MissingReservation || error == LobbyCharaMakeMutationError::InvalidCharaInfo || error == LobbyCharaMakeMutationError::CharacterLimitReached;
}

bool HasPendingReservation(const LobbyClientContext& context)
{
    return context.pendingCharacterId != 0 && context.pendingCharacterWorldId != 0 && !context.pendingCharacterName.empty();
}

LobbyCharaMakeMutationResult ApplyReserveCommand(
    LobbyClientContext&          context,
    const LobbyCharaMakeCommand& command,
    const LobbyCharaMakeWorld&   world)
{
    LobbyCharacterReserveResult reserved = ReserveCharacter(
        context.currentUserId,
        command.packet.slot,
        world.id,
        command.packet.characterName);
    if (!reserved.Succeeded())
    {
        return MakeMutationFailure(
            ToMutationError(reserved.error, LobbyCharaMakeMutationError::InvalidWorld),
            reserved.dbStatus);
    }

    context.pendingCharacterId      = reserved.characterId;
    context.pendingCharacterSlot    = command.packet.slot;
    context.pendingCharacterWorldId = world.id;
    context.pendingCharacterName    = command.packet.characterName;

    LobbyCharaMakeMutationResult result;
    result.dbStatus  = reserved.dbStatus;
    result.cid       = reserved.characterId;
    result.name      = command.packet.characterName;
    result.worldName = world.name;
    return result;
}

LobbyCharaMakeMutationResult ApplyRenameCommand(
    const LobbyClientContext&    context,
    const LobbyCharaMakeCommand& command,
    const LobbyCharaMakeWorld&   world)
{
    LobbyCharacterSimpleMutationResult renamed = RenameCharacter(
        context.currentUserId,
        command.packet.characterId,
        world.id,
        command.packet.characterName);
    if (!renamed.Succeeded())
    {
        return MakeMutationFailure(
            ToMutationError(renamed.error, LobbyCharaMakeMutationError::InvalidWorld),
            renamed.dbStatus);
    }

    LobbyCharaMakeMutationResult result;
    result.dbStatus  = renamed.dbStatus;
    result.cid       = command.packet.characterId;
    result.name      = command.packet.characterName;
    result.worldName = world.name;
    return result;
}

LobbyCharaMakeMutationResult ApplyDeleteCommand(
    const LobbyClientContext&    context,
    const LobbyCharaMakeCommand& command,
    const LobbyCharaMakeWorld&   world)
{
    LobbyCharacterSimpleMutationResult deleted = DeleteCharacter(
        context.currentUserId,
        command.packet.characterId,
        command.packet.characterName);
    if (!deleted.Succeeded())
    {
        return MakeMutationFailure(
            ToMutationError(deleted.error, LobbyCharaMakeMutationError::InvalidWorld),
            deleted.dbStatus);
    }

    // The client shows the reply record in the emptied slot, and id 0 marks it empty.
    LobbyCharaMakeMutationResult result;
    result.dbStatus  = deleted.dbStatus;
    result.name      = command.packet.characterName;
    result.worldName = world.name;
    return result;
}

LobbyCharaMakeMutationResult ApplyRetainerRenameCommand(
    const LobbyCharaMakeCommand& command,
    const LobbyCharaMakeWorld&   world)
{
    // Retainer names are owned by the in-game retainer flow, not
    // character-select: this command's contract is a success echo with
    // no persistence (unlike its rename/delete siblings). The lobby
    // retainer list is display-only. Diverging to a real mutation or an
    // error reply needs client evidence before changing this response.
    LobbyCharaMakeMutationResult result;
    result.name      = command.packet.characterName;
    result.worldName = world.name;
    return result;
}

LobbyCharaMakeMutationResult ApplyMakeCommand(
    LobbyClientContext&          context,
    const LobbyCharaMakeCommand& command,
    const LobbyCharaMakeWorld&   world)
{
    if (!HasPendingReservation(context))
    {
        return MakeMutationFailure(LobbyCharaMakeMutationError::MissingReservation);
    }

    protocol::lobby::CharaInfoParseResult parsed =
        protocol::lobby::ParseCharaInfoFromNewCharRequest(command.packet.characterInfoEncoded);
    if (!parsed.Succeeded())
    {
        return MakeMutationFailure(LobbyCharaMakeMutationError::InvalidCharaInfo);
    }

    std::optional<protocol::lobby::CharaInfo> charaInfo =
        ApplyInitialCharacterCreateState(*parsed.charaInfo);
    if (!charaInfo.has_value())
    {
        return MakeMutationFailure(LobbyCharaMakeMutationError::InvalidCharaInfo);
    }

    LobbyCharaMakeResult made = MakeCharacter(
        context.currentUserId,
        context.pendingCharacterId,
        *charaInfo);
    if (!made.Succeeded())
    {
        return MakeMutationFailure(
            ToMutationError(made.error, LobbyCharaMakeMutationError::InvalidWorld),
            made.dbStatus);
    }

    LobbyCharaMakeMutationResult result;
    result.dbStatus  = made.dbStatus;
    result.cid       = context.pendingCharacterId;
    result.name      = context.pendingCharacterName;
    result.worldName = world.name;

    context.pendingCharacterId      = 0;
    context.pendingCharacterSlot    = 0;
    context.pendingCharacterWorldId = 0;
    context.pendingCharacterName.clear();

    return result;
}

// A make sent on a redialled connection finds no pending reservation, so it is
// reloaded by id. INFERRED: the login order after the redial, and that make
// carries the reserved id (xivl-client-structs:docs/login-state-boundaries.md,
// xivl-decomp:docs/net/lobby-character-operation.md).
std::optional<LobbyCharaMakeMutationResult> ResumeReservation(
    LobbyClientContext& context,
    std::uint32_t       characterId)
{
    if (characterId == 0)
    {
        return MakeMutationFailure(LobbyCharaMakeMutationError::MissingReservation);
    }

    LobbyReservedCharacterResult reserved =
        GetReservedCharacter(context.currentUserId, characterId);
    if (!reserved.Succeeded())
    {
        return MakeMutationFailure(
            ToMutationError(reserved.error, LobbyCharaMakeMutationError::MissingReservation),
            reserved.dbStatus);
    }

    context.pendingCharacterId      = reserved.characterId;
    context.pendingCharacterSlot    = reserved.slot;
    context.pendingCharacterWorldId = reserved.worldId;
    context.pendingCharacterName    = std::move(reserved.name);
    return std::nullopt;
}

LobbyCharaMakeMutationResult ApplyCharacterModifyMutation(
    LobbyClientContext&          context,
    const LobbyCharaMakeCommand& command)
{
    if (command.action == LobbyCharaMakeAction::Make && !HasPendingReservation(context))
    {
        std::optional<LobbyCharaMakeMutationResult> failure =
            ResumeReservation(context, command.packet.characterId);
        if (failure.has_value())
        {
            return *failure;
        }
    }

    // Reserve and rename are the only paths that persist a caller-supplied name, so
    // enforce the name policy here before any world lookup or write. Make reuses the
    // already-validated pending name; delete and retainer-rename do not create one.
    if ((command.action == LobbyCharaMakeAction::Reserve || command.action == LobbyCharaMakeAction::Rename) && !IsValidCharacterName(command.packet.characterName))
    {
        return MakeMutationFailure(LobbyCharaMakeMutationError::InvalidName);
    }

    std::uint32_t worldId = command.packet.worldId;
    if (worldId == 0 && command.action == LobbyCharaMakeAction::Make)
    {
        worldId = context.pendingCharacterWorldId;
    }

    if (worldId == 0 && command.packet.characterId != 0)
    {
        LobbyCharaMakeCharacterResult character =
            GetCharacterWorld(command.packet.characterId);
        if (!character.Succeeded())
        {
            return MakeMutationFailure(
                ToMutationError(character.error, LobbyCharaMakeMutationError::InvalidWorld),
                character.dbStatus);
        }

        worldId = character.character.serverId;
    }

    LobbyCharaMakeWorldResult world = GetWorld(worldId);
    if (!world.Succeeded())
    {
        return MakeMutationFailure(
            ToMutationError(world.error, LobbyCharaMakeMutationError::InvalidWorld),
            world.dbStatus);
    }

    switch (command.action)
    {
        case LobbyCharaMakeAction::Reserve:
            return ApplyReserveCommand(context, command, world.world);
        case LobbyCharaMakeAction::Make:
            return ApplyMakeCommand(context, command, world.world);
        case LobbyCharaMakeAction::Rename:
            return ApplyRenameCommand(context, command, world.world);
        case LobbyCharaMakeAction::Delete:
            return ApplyDeleteCommand(context, command, world.world);
        case LobbyCharaMakeAction::RenameRetainer:
            return ApplyRetainerRenameCommand(command, world.world);
        case LobbyCharaMakeAction::Unknown:
        case LobbyCharaMakeAction::None:
            return MakeMutationFailure(LobbyCharaMakeMutationError::UnsupportedCommand);
    }

    return MakeMutationFailure(LobbyCharaMakeMutationError::UnsupportedCommand);
}

} // namespace

bool LobbyClientSessionResult::Succeeded() const
{
    return error == LobbyError::None && (!packets.empty() || characterModifyCommand.has_value());
}

const LobbyClientContext& LobbyClientSession::Context() const
{
    return context_;
}

void LobbyClientSession::AcceptSecureHandshake(const protocol::lobby::SecurityHandshakePacket& packet)
{
    context_.secureHandshakeAccepted  = true;
    context_.secureEncryptionRequired = true;
    context_.secureTicketPhrase       = packet.ticketPhrase;
    context_.secureClientNumber       = packet.clientNumber;
}

LobbyClientSessionResult LobbyClientSession::ApplyPacket(
    const protocol::SubPacket& subPacket,
    std::uint32_t              timestamp)
{
    protocol::LobbyClientPacketKind kind = protocol::ClassifyLobbyClientPacket(subPacket);
    if (kind == protocol::LobbyClientPacketKind::SessionAcknowledgement)
    {
        SessionHandlerResult handled =
            HandleSessionAcknowledgementPacket(subPacket, timestamp);

        LobbyClientSessionResult result;
        result.error      = handled.error;
        result.parseError = handled.parseError;
        result.dbStatus   = handled.acknowledgement.dbStatus;

        if (result.error != LobbyError::None || !handled.acknowledgement.Succeeded())
        {
            // A failed or rejected re-authentication must not leave the previous
            // principal or its reservation usable on this connection.
            context_.currentUserId = kInvalidAccountId;
            context_.currentSessionToken.clear();
            context_.pendingCharacterId      = 0;
            context_.pendingCharacterSlot    = 0;
            context_.pendingCharacterWorldId = 0;
            context_.pendingCharacterName.clear();
        }
        if (result.error != LobbyError::None)
        {
            return result;
        }

        result.packets = std::move(handled.response.packets);
        if (handled.acknowledgement.Succeeded())
        {
            // A reservation belongs to the account that made it.
            if (context_.currentUserId != handled.acknowledgement.currentUserId)
            {
                context_.pendingCharacterId      = 0;
                context_.pendingCharacterSlot    = 0;
                context_.pendingCharacterWorldId = 0;
                context_.pendingCharacterName.clear();
            }
            context_.currentUserId       = handled.acknowledgement.currentUserId;
            context_.currentSessionToken = handled.acknowledgement.currentSessionToken;
            result.action                = LobbyClientSessionAction::SessionAcknowledged;
            return result;
        }

        result.action = LobbyClientSessionAction::SessionRejected;
        return result;
    }

    if (kind == protocol::LobbyClientPacketKind::GetCharacters || kind == protocol::LobbyClientPacketKind::SelectCharacter)
    {
        LobbyDataHandlerResult handled =
            HandleLobbyDataPacket(subPacket, context_, timestamp);

        LobbyClientSessionResult result;
        result.error      = handled.error;
        result.parseError = handled.parseError;
        result.dataError  = handled.dataError;
        result.dbStatus   = handled.dbStatus;

        if (result.error != LobbyError::None)
        {
            return result;
        }

        result.action  = LobbyClientSessionAction::SentLobbyData;
        result.packets = std::move(handled.response.packets);
        return result;
    }

    if (kind == protocol::LobbyClientPacketKind::CharacterModify)
    {
        if (!context_.IsAuthenticated())
        {
            LobbyClientSessionResult result;
            result.error = LobbyError::MissingAuthenticatedSession;
            return result;
        }

        LobbyCharaMakeHandlerResult handled = HandleCharacterModifyPacket(subPacket);

        LobbyClientSessionResult result;
        result.error      = handled.error;
        result.parseError = handled.parseError;

        if (result.error != LobbyError::None)
        {
            return result;
        }

        result.action                 = LobbyClientSessionAction::RoutedCharaMake;
        result.characterModifyCommand = std::move(handled.command);
        if (result.characterModifyCommand.has_value())
        {
            result.characterModifyMutation = ApplyCharacterModifyMutation(
                context_,
                *result.characterModifyCommand);
            if (result.characterModifyMutation->error == LobbyCharaMakeMutationError::QueryFailed || result.characterModifyMutation->error == LobbyCharaMakeMutationError::InvalidRow)
            {
                result.error    = LobbyError::QueryFailed;
                result.dbStatus = result.characterModifyMutation->dbStatus;
                return result;
            }

            if (!ShouldDeferCharacterModifyResponse(result.characterModifyMutation->error))
            {
                LobbyDataResponseBuildResult response = BuildCharaMakeMutationResponse(
                    *result.characterModifyCommand,
                    *result.characterModifyMutation,
                    timestamp);
                if (!response.Succeeded())
                {
                    result.error = LobbyError::PacketBuildFailed;
                    return result;
                }

                result.packets = std::move(response.packets);
            }
        }
        return result;
    }

    return MakeUnsupportedPacketResult();
}

} // namespace bahamut::lobby
