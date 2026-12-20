#include "lobby_packet_processor.h"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>

namespace bahamut::lobby
{
namespace
{

struct SecurePayloadTransformResult
{
    bool                      success       = false;
    bool                      envelopeValid = true;
    crypto::LobbyCryptoStatus cryptoStatus  = crypto::LobbyCryptoStatus::Ok;
    std::vector<std::uint8_t> payload;
};

[[nodiscard]] std::uint16_t ReadUInt16LittleEndian(
    std::span<const std::uint8_t> bytes,
    std::size_t                   offset)
{
    return static_cast<std::uint16_t>(bytes[offset]) | static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
}

[[nodiscard]] SecurePayloadTransformResult TransformSecurePayload(
    std::span<const std::uint8_t> key,
    std::span<const std::uint8_t> payload,
    bool                          encrypt)
{
    SecurePayloadTransformResult result;
    result.payload.assign(payload.begin(), payload.end());

    std::size_t offset = 0;
    while (offset < result.payload.size())
    {
        if (offset + protocol::kSubPacketHeaderSize > result.payload.size())
        {
            result.envelopeValid = false;
            result.payload.clear();
            return result;
        }

        std::uint16_t subpacketSize = ReadUInt16LittleEndian(result.payload, offset);
        if (subpacketSize < protocol::kSubPacketHeaderSize || offset + subpacketSize > result.payload.size())
        {
            result.envelopeValid = false;
            result.payload.clear();
            return result;
        }

        const std::size_t               bodyOffset  = offset + protocol::kSubPacketHeaderSize;
        const std::size_t               bodySize    = subpacketSize - protocol::kSubPacketHeaderSize;
        crypto::LobbySecureBufferResult transformed = encrypt
                                                          ? crypto::EncryptLobbySecureBlocks(
                                                                key,
                                                                std::span<const std::uint8_t>(result.payload).subspan(bodyOffset, bodySize))
                                                          : crypto::DecryptLobbySecureBlocks(
                                                                key,
                                                                std::span<const std::uint8_t>(result.payload).subspan(bodyOffset, bodySize));
        if (!transformed.Succeeded())
        {
            result.cryptoStatus = transformed.status;
            result.payload.clear();
            return result;
        }

        std::copy(
            transformed.bytes.begin(),
            transformed.bytes.end(),
            result.payload.begin() + static_cast<std::ptrdiff_t>(bodyOffset));
        offset += subpacketSize;
    }

    result.success       = offset == result.payload.size();
    result.envelopeValid = result.success;
    if (!result.success)
    {
        result.payload.clear();
    }

    return result;
}

[[nodiscard]] std::optional<protocol::BasePacket> ReparseTransformedPacket(
    protocol::BasePacket      packet,
    std::vector<std::uint8_t> payload)
{
    packet.payload = std::move(payload);
    packet.subPackets.clear();

    protocol::SubPacketStreamParseResult stream = protocol::ParseSubPacketStream(packet.payload);
    if (!stream.Succeeded() || stream.packets.size() != packet.header.numSubpackets)
    {
        return std::nullopt;
    }

    packet.subPackets = std::move(stream.packets);
    return packet;
}

[[nodiscard]] bool EncryptResponsePackets(
    std::span<const std::uint8_t>      key,
    std::vector<protocol::BasePacket>& packets,
    crypto::LobbyCryptoStatus&         cryptoStatus)
{
    for (protocol::BasePacket& packet : packets)
    {
        SecurePayloadTransformResult encrypted =
            TransformSecurePayload(key, packet.payload, true);
        if (!encrypted.success)
        {
            cryptoStatus = encrypted.cryptoStatus;
            return false;
        }

        packet.payload = std::move(encrypted.payload);
    }

    cryptoStatus = crypto::LobbyCryptoStatus::Ok;
    return true;
}

bool SameResponseGroup(
    const protocol::SubPacket& left,
    const protocol::SubPacket& right)
{
    return left.GameOpcode() == right.GameOpcode();
}

std::optional<std::vector<protocol::BasePacket>> BuildResponseBasePackets(
    std::span<const protocol::SubPacket> subPackets,
    std::uint32_t                        timestamp)
{
    std::vector<protocol::BasePacket> packets;
    std::size_t                       groupStart = 0;

    while (groupStart < subPackets.size())
    {
        std::size_t groupEnd = groupStart + 1;
        while (groupEnd < subPackets.size() && SameResponseGroup(subPackets[groupStart], subPackets[groupEnd]))
        {
            ++groupEnd;
        }

        std::span<const protocol::SubPacket> group(
            subPackets.data() + groupStart,
            groupEnd - groupStart);
        std::optional<protocol::BasePacket> packet = protocol::MakeBasePacket(
            protocol::ConnectionType::Unknown,
            true,
            group,
            timestamp);
        if (!packet.has_value())
        {
            return std::nullopt;
        }

        packets.push_back(std::move(*packet));
        groupStart = groupEnd;
    }

    return packets;
}

LobbyPacketProcessorResult MakeSessionErrorResult(const LobbyClientSessionResult& sessionResult)
{
    LobbyPacketProcessorResult result;
    result.error      = sessionResult.error;
    result.parseError = sessionResult.parseError;
    result.dataError  = sessionResult.dataError;
    result.dbStatus   = sessionResult.dbStatus;
    return result;
}

} // namespace

bool LobbyPacketProcessorResult::Succeeded() const
{
    return error == LobbyError::None && (!packets.empty() || !charaMakeCommands.empty() || secureHandshake.has_value());
}

LobbyPacketProcessorResult ProcessLobbyBasePacket(
    std::span<const std::uint8_t> bytes,
    LobbyClientSession&           session,
    std::uint32_t                 timestamp)
{
    if (protocol::lobby::HasSecurityHandshakePacketSize(bytes))
    {
        protocol::lobby::SecurityHandshakePacketParseResult parsed =
            protocol::lobby::ParseSecurityHandshakePacket(bytes);

        LobbyPacketProcessorResult result;
        result.bytesRead = parsed.bytesRead;
        if (!parsed.Succeeded())
        {
            result.error      = LobbyError::InvalidPacket;
            result.parseError = parsed.error;
            return result;
        }

        session.AcceptSecureHandshake(*parsed.packet);
        result.secureHandshake = *parsed.packet;
        return result;
    }

    const bool                   secureTransport = session.Context().RequiresSecureEncryption();
    crypto::LobbySecureKeyResult secureKey;
    if (secureTransport)
    {
        secureKey = crypto::DeriveLobbySecureBlowfishKey(
            session.Context().secureTicketPhrase,
            session.Context().secureClientNumber);
        if (!secureKey.Succeeded())
        {
            LobbyPacketProcessorResult result;
            result.error        = LobbyError::CryptoError;
            result.cryptoStatus = secureKey.status;
            return result;
        }
    }

    protocol::BasePacketParseResult parsed = protocol::ParseBasePacket(bytes);
    if (!parsed.Succeeded())
    {
        LobbyPacketProcessorResult result;
        result.error      = parsed.error == protocol::PacketParseError::UnsupportedCompression
                                ? LobbyError::UnsupportedCompressedPacket
                                : LobbyError::InvalidBasePacket;
        result.parseError = parsed.error;
        result.bytesRead  = parsed.bytesRead;
        return result;
    }

    if (secureTransport)
    {
        SecurePayloadTransformResult decrypted =
            TransformSecurePayload(secureKey.key, parsed.packet->payload, false);
        if (!decrypted.success)
        {
            LobbyPacketProcessorResult result;
            result.error        = decrypted.envelopeValid
                                      ? LobbyError::CryptoError
                                      : LobbyError::InvalidBasePacket;
            result.cryptoStatus = decrypted.cryptoStatus;
            result.bytesRead    = parsed.bytesRead;
            return result;
        }

        std::optional<protocol::BasePacket> reparsed =
            ReparseTransformedPacket(std::move(*parsed.packet), std::move(decrypted.payload));
        if (!reparsed.has_value())
        {
            LobbyPacketProcessorResult result;
            result.error     = LobbyError::InvalidBasePacket;
            result.bytesRead = parsed.bytesRead;
            return result;
        }

        parsed.packet = std::move(reparsed);
    }

    LobbyPacketProcessorResult result;
    result.bytesRead = parsed.bytesRead;

    for (const protocol::SubPacket& subPacket : parsed.packet->subPackets)
    {
        result.requestSubpacketTypes.push_back(subPacket.header.type);
        std::optional<std::uint16_t> requestOpcode = subPacket.GameOpcode();
        if (requestOpcode.has_value())
        {
            result.requestOpcodes.push_back(*requestOpcode);
        }

        LobbyClientSessionResult sessionResult =
            session.ApplyPacket(subPacket, timestamp);
        if (sessionResult.error != LobbyError::None)
        {
            LobbyPacketProcessorResult errorResult = MakeSessionErrorResult(sessionResult);
            errorResult.bytesRead                  = parsed.bytesRead;
            errorResult.requestSubpacketTypes      = result.requestSubpacketTypes;
            errorResult.requestOpcodes             = result.requestOpcodes;
            return errorResult;
        }

        if (sessionResult.characterModifyCommand.has_value())
        {
            result.charaMakeCommands.push_back(*sessionResult.characterModifyCommand);
        }

        if (sessionResult.characterModifyMutation.has_value())
        {
            result.characterModifyMutations.push_back(*sessionResult.characterModifyMutation);
        }

        std::optional<std::vector<protocol::BasePacket>> responsePackets =
            BuildResponseBasePackets(sessionResult.packets, timestamp);
        if (!responsePackets.has_value())
        {
            result.error = LobbyError::PacketBuildFailed;
            return result;
        }

        result.packets.insert(
            result.packets.end(),
            std::make_move_iterator(responsePackets->begin()),
            std::make_move_iterator(responsePackets->end()));
    }

    if (secureTransport && !result.packets.empty())
    {
        if (!EncryptResponsePackets(secureKey.key, result.packets, result.cryptoStatus))
        {
            result.error = LobbyError::CryptoError;
            result.packets.clear();
            return result;
        }
    }

    return result;
}

} // namespace bahamut::lobby
