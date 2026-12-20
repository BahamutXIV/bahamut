#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace bahamut::protocol::game::support
{

// Plain enum: values mix with raw wire bytes.
// Wire values shared with DecodeLuaParams; do not renumber.
enum LuaParamTag : std::uint8_t
{
    LUA_PARAM_INT32 = 0x00,
    // A nonintegral number as float32 bits.
    // xivl-client-structs:docs/bazaar-native-wire-contract.md
    LUA_PARAM_FLOAT      = 0x01,
    LUA_PARAM_STRING     = 0x02,
    LUA_PARAM_TRUE       = 0x03,
    LUA_PARAM_FALSE      = 0x04,
    LUA_PARAM_NIL        = 0x05,
    LUA_PARAM_ACTOR      = 0x06,
    LUA_PARAM_ITEM_REF   = 0x07,
    LUA_PARAM_ITEM_OFFER = 0x08,
    LUA_PARAM_TYPE9      = 0x09,
    // An item by value (itemId, quantity, quality) for the {item} macro of log texts.
    LUA_PARAM_ITEM = 0x0A,
    LUA_PARAM_BYTE = 0x0C,
    // Frozen Lua-param terminator wire byte.
    LUA_PARAM_END   = 0x0F,
    LUA_PARAM_SHORT = 0x1B,
};

struct LuaItemReference
{
    std::uint16_t slot      = 0;
    std::uint8_t  packageId = 0;
};

struct LuaItemReferenceList
{
    std::uint32_t                 actorId = 0;
    std::vector<LuaItemReference> references;
    std::size_t                   encodedSize = 0;
};

// The input begins after tag 0x08. The encoded size includes that tag.
[[nodiscard]] std::optional<LuaItemReferenceList> DecodeLuaItemReferenceList(
    std::span<const std::uint8_t> bytes);

// Returns nullopt for variable-width, terminal, and unknown types.
[[nodiscard]] constexpr std::optional<std::size_t> LuaParamFixedWidth(std::uint8_t type)
{
    switch (type)
    {
        case LUA_PARAM_TRUE:
        case LUA_PARAM_FALSE:
        case LUA_PARAM_NIL:
            return 0;
        case LUA_PARAM_BYTE:
            return 1;
        case LUA_PARAM_SHORT:
            return 2;
        case LUA_PARAM_INT32:
        case LUA_PARAM_FLOAT:
        case LUA_PARAM_ACTOR:
            return 4;
        case LUA_PARAM_ITEM_REF:
            return 7;
        case LUA_PARAM_ITEM:
            return 9;
        case LUA_PARAM_TYPE9:
            return 16;
        default:
            return std::nullopt;
    }
}

// Only 0x0F at a type position terminates; value bytes may also equal 0x0F.
[[nodiscard]] std::optional<std::size_t> FindLuaParamTerminator(std::span<const std::uint8_t> bytes);

// Typed-Lua payloads use big-endian integers, unlike the outer game packet.
// Append operations allow init fragments; terminate once after composing them.
void AppendLuaNil(std::vector<std::uint8_t>& bytes);
void AppendLuaBoolean(std::vector<std::uint8_t>& bytes, bool value);
void AppendLuaInt32(std::vector<std::uint8_t>& bytes, std::int32_t value);
void AppendLuaActor(std::vector<std::uint8_t>& bytes, std::uint32_t actorId);
void AppendLuaString(std::vector<std::uint8_t>& bytes, std::string_view value);
void AppendLuaByte(std::vector<std::uint8_t>& bytes, std::uint8_t value);
void AppendLuaItemRef(
    std::vector<std::uint8_t>& bytes,
    std::uint32_t              actorId,
    std::uint8_t               unknown,
    std::uint8_t               slot,
    std::uint8_t               packageId);
void AppendLuaItem(
    std::vector<std::uint8_t>& bytes,
    std::uint32_t              itemId,
    std::uint32_t              quantity,
    std::uint8_t               quality);
void AppendLuaEnd(std::vector<std::uint8_t>& bytes);

} // namespace bahamut::protocol::game::support
