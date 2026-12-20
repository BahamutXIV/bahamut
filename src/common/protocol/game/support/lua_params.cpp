#include "protocol/game/support/lua_params.h"

#include "protocol/game/support/wire_util.h"

namespace bahamut::protocol::game::support
{
namespace
{

void AppendBigEndianUInt32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

} // namespace

void AppendLuaNil(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(LUA_PARAM_NIL);
}

void AppendLuaBoolean(std::vector<std::uint8_t>& bytes, bool value)
{
    bytes.push_back(value ? LUA_PARAM_TRUE : LUA_PARAM_FALSE);
}

void AppendLuaInt32(std::vector<std::uint8_t>& bytes, std::int32_t value)
{
    bytes.push_back(LUA_PARAM_INT32);
    AppendBigEndianUInt32(bytes, static_cast<std::uint32_t>(value));
}

void AppendLuaActor(std::vector<std::uint8_t>& bytes, std::uint32_t actorId)
{
    bytes.push_back(LUA_PARAM_ACTOR);
    AppendBigEndianUInt32(bytes, actorId);
}

void AppendLuaString(std::vector<std::uint8_t>& bytes, std::string_view value)
{
    bytes.push_back(LUA_PARAM_STRING);
    bytes.insert(bytes.end(), value.begin(), value.end());
    bytes.push_back(0x00);
}

void AppendLuaByte(std::vector<std::uint8_t>& bytes, std::uint8_t value)
{
    bytes.push_back(LUA_PARAM_BYTE);
    bytes.push_back(value);
}

void AppendLuaItemRef(
    std::vector<std::uint8_t>& bytes,
    std::uint32_t              actorId,
    std::uint8_t               unknown,
    std::uint8_t               slot,
    std::uint8_t               packageId)
{
    bytes.push_back(LUA_PARAM_ITEM_REF);
    AppendBigEndianUInt32(bytes, actorId);
    bytes.push_back(unknown);
    bytes.push_back(slot);
    bytes.push_back(packageId);
}

void AppendLuaItem(
    std::vector<std::uint8_t>& bytes,
    std::uint32_t              itemId,
    std::uint32_t              quantity,
    std::uint8_t               quality)
{
    bytes.push_back(LUA_PARAM_ITEM);
    AppendBigEndianUInt32(bytes, itemId);
    AppendBigEndianUInt32(bytes, quantity);
    bytes.push_back(quality);
}

void AppendLuaEnd(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(LUA_PARAM_END);
}

std::optional<LuaItemReferenceList> DecodeLuaItemReferenceList(
    std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < 12)
    {
        return std::nullopt;
    }

    const std::uint8_t count = bytes[7];
    if (count < 2)
    {
        return std::nullopt;
    }
    // xivl-decomp:docs/event/counted-lua-item-references.md
    const std::size_t encodedSize = 3U * count + 7U;
    const std::size_t bodySize    = encodedSize - 1U;
    if (bytes.size() < bodySize ||
        bytes[bodySize - 1U] != static_cast<std::uint8_t>(encodedSize))
    {
        return std::nullopt;
    }

    LuaItemReferenceList list;
    list.actorId     = (static_cast<std::uint32_t>(bytes[0]) << 24U) |
                       (static_cast<std::uint32_t>(bytes[1]) << 16U) |
                       (static_cast<std::uint32_t>(bytes[2]) << 8U) |
                       static_cast<std::uint32_t>(bytes[3]);
    list.encodedSize = encodedSize;
    list.references.reserve(count);
    list.references.push_back({ static_cast<std::uint16_t>((bytes[4] << 8U) | bytes[5]), bytes[6] });
    for (std::size_t index = 1; index < count; ++index)
    {
        const std::size_t offset = 8U + 3U * (index - 1U);
        list.references.push_back({ static_cast<std::uint16_t>((bytes[offset] << 8U) | bytes[offset + 1U]),
                                    bytes[offset + 2U] });
    }
    return list;
}

std::optional<std::size_t> FindLuaParamTerminator(std::span<const std::uint8_t> bytes)
{
    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        const std::uint8_t type = bytes[offset];
        if (type == LUA_PARAM_END)
        {
            return offset;
        }
        ++offset;

        if (type == LUA_PARAM_STRING)
        {
            std::optional<std::size_t> nul = FindNullTerminator(bytes, offset);
            if (!nul.has_value())
            {
                return std::nullopt;
            }
            offset = *nul + 1;
            continue;
        }

        if (type == LUA_PARAM_ITEM_OFFER)
        {
            const auto list = DecodeLuaItemReferenceList(bytes.subspan(offset));
            if (!list.has_value())
            {
                return std::nullopt;
            }
            offset += list->encodedSize - 1U;
            continue;
        }

        std::optional<std::size_t> width = LuaParamFixedWidth(type);
        if (!width.has_value() || bytes.size() - offset < *width)
        {
            return std::nullopt;
        }
        offset += *width;
    }

    return std::nullopt;
}

} // namespace bahamut::protocol::game::support
