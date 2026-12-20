#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace bahamut::lua
{

enum class LuaScriptResolveError
{
    None,
    MissingScriptsRoot,
    EmptyPath,
    UnsafePath,
    NotFound
};

// relativePath keeps the caller's case and joins segments with '/'. cacheKey is
// its lowercase form without a trailing ".lua"; it is empty on failure and for
// a path that is only ".lua".
struct LuaScriptPathResult
{
    LuaScriptResolveError error = LuaScriptResolveError::None;
    std::string           cacheKey;
    std::string           relativePath;
};

// Strips "./" and "scripts/" prefixes, converts '\' to '/', drops empty
// segments and rejects absolute paths, drive colons, "." and "..".
[[nodiscard]] LuaScriptPathResult NormalizeScriptPath(std::string_view scriptPath);

struct LuaScriptResolveResult
{
    LuaScriptResolveError error = LuaScriptResolveError::None;
    std::filesystem::path path;
    std::filesystem::path relativePath;

    [[nodiscard]] bool Succeeded() const;
};

class LuaScriptResolver
{
public:
    explicit LuaScriptResolver(std::filesystem::path scriptsRoot);

    [[nodiscard]] const std::filesystem::path& ScriptsRoot() const;

    [[nodiscard]] LuaScriptResolveResult ResolveModule(std::string_view moduleName) const;
    [[nodiscard]] LuaScriptResolveResult ResolveScript(std::string_view scriptPath) const;

private:
    std::filesystem::path scriptsRoot_;
};

} // namespace bahamut::lua
