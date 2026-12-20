#include "protocol/game/s2c/0x00c9_selected_group_chat.h"

#include "protocol/game/c2s/0x00c9_party_chat.h"
#include "protocol/game/support/wire_util.h"
#include "protocol/opcodes.h"

#include <algorithm>
#include <vector>

namespace bahamut::protocol::world
{
namespace
{

inline constexpr std::size_t kTokenOffset      = 0x00;
inline constexpr std::size_t kSenderNameOffset = 0x04;
inline constexpr std::size_t kMessageOffset    = 0x24;

[[nodiscard]] bool WriteUtf8Field(
    std::vector<std::uint8_t>& payload,
    std::size_t                offset,
    std::size_t                fieldSize,
    std::string_view           value)
{
    if (value.find('\0') != std::string_view::npos)
    {
        return false;
    }

    std::optional<std::size_t> prefix = game::support::Utf8PrefixLength(
        value, fieldSize - 1);
    if (!prefix.has_value())
    {
        return false;
    }

    std::copy_n(
        reinterpret_cast<const std::uint8_t*>(value.data()),
        *prefix,
        payload.begin() + static_cast<std::ptrdiff_t>(offset));
    return true;
}

} // namespace

std::optional<SubPacket> BuildSelectedGroupChatMessagePacket(
    std::uint32_t    selectedGroupEntryToken,
    std::string_view senderName,
    std::string_view message)
{
    if (selectedGroupEntryToken == 0 ||
        message.size() > kSelectedGroupChatMessageSize ||
        message.find('\0') != std::string_view::npos)
    {
        return std::nullopt;
    }

    std::vector<std::uint8_t> payload(kSelectedGroupChatPayloadSize, 0);
    if (!game::support::WriteUInt32At(payload, kTokenOffset, selectedGroupEntryToken) ||
        !WriteUtf8Field(payload, kSenderNameOffset, kSelectedGroupChatSenderNameSize, senderName))
    {
        return std::nullopt;
    }

    // Relay the bounded message unchanged, including non-UTF-8 control payloads.
    // See docs/protocol/chat-text.md and AT-CHAT-002.
    std::copy(message.begin(), message.end(), payload.begin() + kMessageOffset);

    return MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(WorldServerOpcode::SelectedGroupChat),
        0,
        payload,
        kPartyChatSelector);
}

} // namespace bahamut::protocol::world
