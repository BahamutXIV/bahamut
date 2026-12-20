#pragma once

#include "hash/murmur2.h"
#include "protocol/game/s2c/0x0137_set_actor_property.h"

#include <cstdint>
#include <string_view>

namespace bahamut::map
{

// Actor property ids are the MurmurHash2 of the property path.
[[nodiscard]] inline std::uint32_t PropertyId(std::string_view name)
{
    return hash::MurmurHash2(name);
}

[[nodiscard]] inline protocol::map::SetActorPropertyValue ByteProperty(
    std::string_view name,
    std::uint8_t     value)
{
    return protocol::map::MakeSetActorPropertyByte(PropertyId(name), value);
}

[[nodiscard]] inline protocol::map::SetActorPropertyValue UInt16Property(
    std::string_view name,
    std::uint16_t    value)
{
    return protocol::map::MakeSetActorPropertyUInt16(PropertyId(name), value);
}

[[nodiscard]] inline protocol::map::SetActorPropertyValue UInt32Property(
    std::string_view name,
    std::uint32_t    value)
{
    return protocol::map::MakeSetActorPropertyUInt32(PropertyId(name), value);
}

[[nodiscard]] inline protocol::map::SetActorPropertyValue Float32Property(
    std::string_view name,
    float            value)
{
    return protocol::map::MakeSetActorPropertyFloat32(PropertyId(name), value);
}

} // namespace bahamut::map
