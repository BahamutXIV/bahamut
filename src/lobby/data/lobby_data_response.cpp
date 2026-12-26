#include "data/lobby_data_response.h"

#include "character/character_creator_utils.h"
#include "data/enums/class_name.h"
#include "data/enums/initial_town.h"
#include "data/enums/tribe.h"
#include "packets/s2c/0x0002_error.h"
#include "packets/s2c/0x000d_character_list.h"
#include "packets/s2c/0x000e_chara_creator.h"
#include "packets/s2c/0x000f_select_character_confirm.h"
#include "packets/s2c/0x0015_world_list.h"
#include "packets/s2c/0x0016_import_list.h"
#include "packets/s2c/0x0017_retainer_list.h"
#include "packets/support/chara_info.h"

#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace bahamut::lobby
{
namespace
{

constexpr std::uint32_t kFallbackInitialTown  = static_cast<std::uint32_t>(InitialTown::LimsaLominsa);
constexpr std::uint32_t kFallbackTribe        = static_cast<std::uint32_t>(Tribe::MidlanderMale);
constexpr std::uint32_t kFallbackCurrentClass = ClassIdValue(ClassId::Gla);
constexpr std::uint32_t kFallbackCurrentLevel = 1;

std::uint32_t NormalizeInitialTown(std::uint8_t initialTown)
{
    const bool valid = static_cast<InitialTown>(initialTown) >= InitialTown::LimsaLominsa && static_cast<InitialTown>(initialTown) <= InitialTown::Uldah;
    return valid ? initialTown : kFallbackInitialTown;
}

std::uint32_t NormalizeTribe(std::uint8_t tribe)
{
    const bool valid = static_cast<Tribe>(tribe) >= Tribe::MidlanderMale && static_cast<Tribe>(tribe) <= Tribe::HellsguardMale;
    return valid ? tribe : kFallbackTribe;
}

// The client's character select screen rejects a guardian of 0 or a nameday
// outside month 1..12 and day 1..32, and names twelve guardians.
std::uint32_t NormalizeOneBased(std::uint32_t value, std::uint32_t last)
{
    return value >= 1 && value <= last ? value : 1;
}

std::string FindWorldName(std::span<const WorldListEntry> worlds, std::uint16_t serverId)
{
    for (const WorldListEntry& world : worlds)
    {
        if (world.id == serverId)
        {
            return world.name;
        }
    }

    return "Unknown";
}

// Fixed population/status indicator reported for every world until
// per-world population is modeled; the client renders it in the list.
constexpr std::uint32_t kDefaultWorldPopulation = 2;

protocol::lobby::WorldListEntry ToProtocolWorld(const WorldListEntry& world)
{
    return {
        world.id,
        world.listPosition,
        kDefaultWorldPopulation,
        world.name
    };
}

protocol::lobby::CharaInfo MakeCharacterListCharaInfo(const CharacterListEntry& character)
{
    protocol::lobby::CharaInfo charaInfo;
    charaInfo.guardian     = NormalizeOneBased(character.guardian, 12);
    charaInfo.birthMonth   = NormalizeOneBased(character.birthMonth, 12);
    charaInfo.birthDay     = NormalizeOneBased(character.birthDay, 32);
    charaInfo.initialTown  = NormalizeInitialTown(character.initialTown);
    charaInfo.tribe        = NormalizeTribe(character.tribe);
    charaInfo.currentClass = character.currentClass != kNoClassId
                                 ? ClassIdValue(character.currentClass)
                                 : kFallbackCurrentClass;
    charaInfo.currentLevel = character.currentLevel != 0
                                 ? character.currentLevel
                                 : kFallbackCurrentLevel;
    if (character.hasAppearance)
    {
        charaInfo.appearance = character.appearance;
    }

    return charaInfo;
}

std::optional<protocol::lobby::CharaInfo> PrepareCharacterListCharaInfo(
    const CharacterListEntry& character)
{
    protocol::lobby::CharaInfo charaInfo = MakeCharacterListCharaInfo(character);
    if (character.hasAppearance)
    {
        return charaInfo;
    }

    std::optional<protocol::lobby::CharaInfo> prepared =
        ApplyInitialCharacterCreateState(charaInfo);
    if (prepared.has_value())
    {
        return prepared;
    }

    charaInfo.initialTown  = kFallbackInitialTown;
    charaInfo.tribe        = kFallbackTribe;
    charaInfo.currentClass = kFallbackCurrentClass;
    charaInfo.currentLevel = charaInfo.currentLevel != 0
                                 ? charaInfo.currentLevel
                                 : kFallbackCurrentLevel;
    return ApplyInitialCharacterCreateState(charaInfo);
}

std::vector<std::uint8_t> BuildCharacterAppearanceData(const CharacterListEntry& character)
{
    std::optional<protocol::lobby::CharaInfo> charaInfo =
        PrepareCharacterListCharaInfo(character);
    if (!charaInfo.has_value())
    {
        return {};
    }

    std::optional<std::string> encoded =
        protocol::lobby::BuildCharaInfoForCharaList(character.name, *charaInfo);
    if (!encoded.has_value())
    {
        return {};
    }

    return std::vector<std::uint8_t>(encoded->begin(), encoded->end());
}

protocol::lobby::CharacterListEntry ToProtocolCharacter(
    const CharacterListEntry&       character,
    std::span<const WorldListEntry> worlds)
{
    return {
        character.id,
        character.currentZoneId,
        character.name,
        FindWorldName(worlds, character.serverId),
        character.isLegacy,
        character.renameRequired,
        BuildCharacterAppearanceData(character)
    };
}

protocol::lobby::RetainerListEntry ToProtocolRetainer(
    const RetainerListEntry& retainer)
{
    return {
        retainer.id,
        retainer.characterId,
        retainer.name,
        retainer.renameRequired
    };
}

LobbyDataResponseBuildResult BuildTextRowErrorResponse(
    std::uint64_t sequence,
    std::uint32_t errorCode,
    std::uint32_t textId,
    std::uint32_t timestamp)
{
    protocol::lobby::ErrorPacket errorPacket;
    errorPacket.sequence  = sequence;
    errorPacket.errorCode = errorCode;
    errorPacket.textId    = textId;

    std::optional<protocol::SubPacket> packet =
        protocol::lobby::BuildErrorPacket(errorPacket, timestamp);
    if (!packet.has_value())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    return { LobbyDataResponseError::None, { *packet } };
}

} // namespace

bool LobbyDataResponseBuildResult::Succeeded() const
{
    return error == LobbyDataResponseError::None && !packets.empty();
}

LobbyDataResponseBuildResult BuildWorldListResponses(
    std::uint64_t                   sequence,
    std::span<const WorldListEntry> worlds,
    std::uint32_t                   timestamp)
{
    std::vector<protocol::lobby::WorldListEntry> protocolWorlds;
    protocolWorlds.reserve(worlds.size());
    for (const WorldListEntry& world : worlds)
    {
        protocolWorlds.push_back(ToProtocolWorld(world));
    }

    std::optional<std::vector<protocol::SubPacket>> packets =
        protocol::lobby::BuildWorldListPackets(sequence, protocolWorlds, timestamp);
    if (!packets.has_value())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    return { LobbyDataResponseError::None, std::move(*packets) };
}

LobbyDataResponseBuildResult BuildCharacterListResponses(
    std::uint64_t                       sequence,
    std::span<const CharacterListEntry> characters,
    std::span<const WorldListEntry>     worlds,
    std::uint32_t                       timestamp)
{
    std::vector<protocol::lobby::CharacterListEntry> protocolCharacters;
    protocolCharacters.reserve(characters.size());
    for (const CharacterListEntry& character : characters)
    {
        protocolCharacters.push_back(ToProtocolCharacter(character, worlds));
    }

    std::optional<std::vector<protocol::SubPacket>> packets =
        protocol::lobby::BuildCharacterListPackets(sequence, protocolCharacters, timestamp);
    if (!packets.has_value())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    return { LobbyDataResponseError::None, std::move(*packets) };
}

LobbyDataResponseBuildResult BuildImportListResponses(
    std::uint64_t                sequence,
    std::span<const std::string> names,
    std::uint32_t                timestamp)
{
    std::optional<std::vector<protocol::SubPacket>> packets =
        protocol::lobby::BuildImportListPackets(sequence, names, timestamp);
    if (!packets.has_value())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    return { LobbyDataResponseError::None, std::move(*packets) };
}

LobbyDataResponseBuildResult BuildRetainerListResponses(
    std::uint64_t                      sequence,
    std::span<const RetainerListEntry> retainers,
    std::uint32_t                      timestamp)
{
    std::vector<protocol::lobby::RetainerListEntry> protocolRetainers;
    protocolRetainers.reserve(retainers.size());
    for (const RetainerListEntry& retainer : retainers)
    {
        protocolRetainers.push_back(ToProtocolRetainer(retainer));
    }

    std::optional<std::vector<protocol::SubPacket>> packets =
        protocol::lobby::BuildRetainerListPackets(sequence, protocolRetainers, timestamp);
    if (!packets.has_value())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    return { LobbyDataResponseError::None, std::move(*packets) };
}

LobbyDataResponseBuildResult BuildWorldUnavailableErrorResponse(
    std::uint64_t sequence,
    std::uint32_t timestamp)
{
    protocol::lobby::ErrorPacket errorPacket;
    errorPacket.sequence = sequence;
    errorPacket.textId   = kWorldUnavailableErrorCode;
    errorPacket.message  = std::string(kWorldUnavailableErrorMessage);

    std::optional<protocol::SubPacket> packet =
        protocol::lobby::BuildErrorPacket(errorPacket, timestamp);
    if (!packet.has_value())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    return { LobbyDataResponseError::None, { *packet } };
}

LobbyDataResponseBuildResult BuildCharaMakeMutationResponse(
    const LobbyCharaMakeCommand&        command,
    const LobbyCharaMakeMutationResult& mutation,
    std::uint32_t                       timestamp)
{
    if (mutation.error == LobbyCharaMakeMutationError::InvalidWorld)
    {
        return BuildWorldUnavailableErrorResponse(command.packet.sequence, timestamp);
    }

    if (mutation.error == LobbyCharaMakeMutationError::NameTaken)
    {
        return BuildTextRowErrorResponse(command.packet.sequence, kCharacterNameTakenErrorCode, kCharacterNameTakenTextId, timestamp);
    }

    if (mutation.error == LobbyCharaMakeMutationError::InvalidName)
    {
        return BuildTextRowErrorResponse(command.packet.sequence, kCharacterNameInvalidErrorCode, kCharacterNameInvalidTextId, timestamp);
    }

    if (!mutation.Succeeded())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    protocol::lobby::CharaCreatorPacket packet;
    packet.sequence      = command.packet.sequence;
    packet.command       = command.packet.command;
    packet.cid           = mutation.cid;
    packet.ticket        = 1;
    packet.characterName = mutation.name;
    packet.worldName     = mutation.worldName;

    if (command.action == LobbyCharaMakeAction::Make || command.action == LobbyCharaMakeAction::Rename || command.action == LobbyCharaMakeAction::Delete)
    {
        packet.pid  = protocol::lobby::CharacterSlotKey(command.packet.slot);
        packet.slot = command.packet.slot;
    }

    std::optional<protocol::SubPacket> subPacket =
        protocol::lobby::BuildCharaCreatorPacket(packet, timestamp);
    if (!subPacket.has_value())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    return { LobbyDataResponseError::None, { *subPacket } };
}

LobbyDataResponseBuildResult BuildSelectCharacterConfirmResponse(
    std::uint64_t                sequence,
    std::uint32_t                admissionCredential,
    std::string_view             sessionToken,
    const SelectedWorldEndpoint& endpoint,
    std::uint64_t                selectCharacterTicket,
    std::uint32_t                timestamp)
{
    protocol::lobby::SelectCharacterConfirmPacket packet;
    packet.sequence              = sequence;
    packet.admissionCredential   = admissionCredential;
    packet.characterId           = endpoint.characterId;
    packet.sessionToken          = std::string(sessionToken);
    packet.worldAddress          = endpoint.address;
    packet.worldPort             = endpoint.port;
    packet.selectCharacterTicket = selectCharacterTicket;

    std::optional<protocol::SubPacket> subPacket =
        protocol::lobby::BuildSelectCharacterConfirmPacket(packet, timestamp);
    if (!subPacket.has_value())
    {
        return { LobbyDataResponseError::PacketBuildFailed, {} };
    }

    return { LobbyDataResponseError::None, { *subPacket } };
}

} // namespace bahamut::lobby
