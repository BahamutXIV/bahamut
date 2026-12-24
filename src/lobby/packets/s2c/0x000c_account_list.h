#pragma once

#include "protocol/sub_packet.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace bahamut::protocol::lobby
{

inline constexpr std::uint16_t kAccountListMaxPerPacket     = 8;
inline constexpr std::size_t   kAccountListPayloadSize      = 0x280;
inline constexpr std::size_t   kEmptyAccountListPayloadSize = 0x210;
inline constexpr std::size_t   kLobbyAccountNameSize        = 0x40;

// Response header bytes +0x0A and +0x0B, values from
// xivl-captures:studies/lobby-handshake-triage/derived/record-census.md
// ("Session response header"). The client stores both. It uses +0x0A as its
// region value (xivl-decomp:docs/net/lobby-service-account-list.md). The meaning
// of +0x0B is unknown.
inline constexpr std::uint8_t kAccountListRegionByte  = 0x02;
inline constexpr std::uint8_t kAccountListUnknownByte = 0x99;

struct AccountListEntry
{
    std::uint32_t id = 0;
    std::string   name;
};

[[nodiscard]] std::optional<std::vector<SubPacket>> BuildAccountListPackets(
    std::uint64_t                     sequence,
    std::span<const AccountListEntry> accounts,
    std::uint32_t                     timestamp = 0);

struct AccountListPage
{
    std::uint64_t                 sequence    = 0;
    std::uint8_t                  listTracker = 0;
    std::vector<AccountListEntry> accounts;
};

struct AccountListPageParseResult
{
    std::optional<AccountListPage> page;
    PacketParseError               error = PacketParseError::None;

    [[nodiscard]] bool Succeeded() const;
};

// Parses one AccountList response subpacket (see BuildAccountListPackets for
// the layout this mirrors). A full account list may span more than one
// subpacket when it exceeds kAccountListMaxPerPacket entries; callers
// combine pages across the subpackets of one response BasePacket.
[[nodiscard]] AccountListPageParseResult ParseAccountListPacket(const SubPacket& subPacket);

} // namespace bahamut::protocol::lobby
