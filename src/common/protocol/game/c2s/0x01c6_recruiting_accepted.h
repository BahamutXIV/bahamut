#pragma once

#include "protocol/sub_packet.h"

#include <array>
#include <cstdint>
#include <optional>

namespace bahamut::protocol::map
{

struct RecruitingAcceptedPacket
{
    // Opaque selected-row words; +0x0C is not part of the key.
    // xivl-client-structs:docs/search-recruitment-wire-contract.md#recruitment-list-and-answer
    std::array<std::uint32_t, 5> key = {};
};

struct RecruitingAcceptedPacketParseResult
{
    std::optional<RecruitingAcceptedPacket> packet;
    PacketParseError                        error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

[[nodiscard]] RecruitingAcceptedPacketParseResult ParseRecruitingAcceptedPacket(
    const SubPacket& subPacket);

} // namespace bahamut::protocol::map
