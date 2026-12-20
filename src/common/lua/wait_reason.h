#pragma once

#include <optional>
#include <string_view>

namespace bahamut::lua
{

enum class LuaWaitReason
{
    Time,
    Signal,
    Event
};

[[nodiscard]] std::optional<LuaWaitReason> ParseLuaWaitReason(std::string_view reason);
[[nodiscard]] std::string_view             ToString(LuaWaitReason reason);

} // namespace bahamut::lua
