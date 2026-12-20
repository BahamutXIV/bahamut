#include "lua/lua_cache.h"

namespace bahamut::lua
{

sol::reference LuaCache::Find(std::string_view key) const
{
    auto it = entries_.find(key);
    if (it == entries_.end())
    {
        return sol::reference();
    }
    return it->second;
}

const sol::reference* LuaCache::FindEntry(std::string_view key) const
{
    auto it = entries_.find(key);
    return it == entries_.end() ? nullptr : &it->second;
}

void LuaCache::Store(std::string key, sol::reference value)
{
    entries_.insert_or_assign(std::move(key), std::move(value));
}

void LuaCache::Clear()
{
    entries_.clear();
}

} // namespace bahamut::lua
