#include "lua/wait_reason.h"

namespace bahamut::lua
{

std::optional<LuaWaitReason> ParseLuaWaitReason(std::string_view reason)
{
    if (reason == "_WAIT_TIME")
    {
        return LuaWaitReason::Time;
    }

    if (reason == "_WAIT_SIGNAL")
    {
        return LuaWaitReason::Signal;
    }

    if (reason == "_WAIT_EVENT")
    {
        return LuaWaitReason::Event;
    }

    return std::nullopt;
}

std::string_view ToString(LuaWaitReason reason)
{
    switch (reason)
    {
        case LuaWaitReason::Time:
            return "_WAIT_TIME";
        case LuaWaitReason::Signal:
            return "_WAIT_SIGNAL";
        case LuaWaitReason::Event:
            return "_WAIT_EVENT";
    }

    return "";
}

} // namespace bahamut::lua
