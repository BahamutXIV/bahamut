#include "lua/script_resolver.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <utility>
#include <vector>

namespace bahamut::lua
{
namespace
{

[[nodiscard]] bool EqualAsciiIgnoreCase(std::string_view left, std::string_view right)
{
    if (left.size() != right.size())
    {
        return false;
    }

    for (std::size_t index = 0; index < left.size(); ++index)
    {
        const unsigned char leftChar  = static_cast<unsigned char>(left[index]);
        const unsigned char rightChar = static_cast<unsigned char>(right[index]);
        if (std::tolower(leftChar) != std::tolower(rightChar))
        {
            return false;
        }
    }

    return true;
}

[[nodiscard]] LuaScriptResolveResult MakeFailure(LuaScriptResolveError error)
{
    return { error, {}, {} };
}

[[nodiscard]] bool ResolveExistingPathCaseInsensitive(
    const std::filesystem::path& root,
    const std::filesystem::path& relativePath,
    std::filesystem::path&       resolvedPath)
{
    std::error_code errorCode;
    if (!std::filesystem::is_directory(root, errorCode))
    {
        return false;
    }

    std::filesystem::path current = root;
    for (const std::filesystem::path& part : relativePath)
    {
        const std::string wanted = part.string();
        bool              found  = false;

        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(current, errorCode))
        {
            if (errorCode)
            {
                return false;
            }

            if (EqualAsciiIgnoreCase(entry.path().filename().string(), wanted))
            {
                current = entry.path();
                found   = true;
                break;
            }
        }

        if (!found)
        {
            return false;
        }
    }

    if (!std::filesystem::is_regular_file(current, errorCode))
    {
        return false;
    }

    resolvedPath = current.lexically_normal();
    return true;
}

[[nodiscard]] LuaScriptResolveResult ResolveCandidate(
    const std::filesystem::path& scriptsRoot,
    const std::filesystem::path& relativePath)
{
    std::error_code errorCode;
    if (!std::filesystem::is_directory(scriptsRoot, errorCode))
    {
        return MakeFailure(LuaScriptResolveError::MissingScriptsRoot);
    }

    std::vector<std::filesystem::path> candidates;
    candidates.push_back(relativePath);
    if (!relativePath.has_extension())
    {
        std::filesystem::path withExtension = relativePath;
        withExtension += ".lua";
        candidates.push_back(withExtension);
    }

    for (const std::filesystem::path& candidate : candidates)
    {
        std::filesystem::path resolvedPath;
        if (ResolveExistingPathCaseInsensitive(scriptsRoot, candidate, resolvedPath))
        {
            std::filesystem::path resolvedRelativePath = resolvedPath.lexically_relative(scriptsRoot);
            return { LuaScriptResolveError::None, resolvedPath, resolvedRelativePath };
        }
    }

    return MakeFailure(LuaScriptResolveError::NotFound);
}

} // namespace

LuaScriptPathResult NormalizeScriptPath(std::string_view scriptPath)
{
    LuaScriptPathResult result;

    std::string normalized(scriptPath);
    std::replace(normalized.begin(), normalized.end(), '\\', '/');

    while (normalized.rfind("./", 0) == 0)
    {
        normalized.erase(0, 2);
    }

    constexpr std::string_view kScriptsPrefix = "scripts/";
    if (normalized.rfind(kScriptsPrefix, 0) == 0)
    {
        normalized.erase(0, kScriptsPrefix.size());
    }

    if (normalized.empty())
    {
        result.error = LuaScriptResolveError::EmptyPath;
        return result;
    }

    if (normalized.front() == '/' || normalized.find(':') != std::string::npos)
    {
        result.error = LuaScriptResolveError::UnsafePath;
        return result;
    }

    std::string relativePath;
    std::size_t offset = 0;
    while (offset < normalized.size())
    {
        const std::size_t slash = normalized.find('/', offset);
        const std::size_t length =
            slash == std::string::npos ? normalized.size() - offset : slash - offset;
        const std::string_view segment(normalized.data() + offset, length);
        if (!segment.empty())
        {
            if (segment == "." || segment == "..")
            {
                result.error = LuaScriptResolveError::UnsafePath;
                return result;
            }

            if (!relativePath.empty())
            {
                relativePath.push_back('/');
            }
            relativePath.append(segment);
        }

        if (slash == std::string::npos)
        {
            break;
        }
        offset = slash + 1;
    }

    std::string cacheKey = relativePath;
    std::transform(
        cacheKey.begin(),
        cacheKey.end(),
        cacheKey.begin(),
        [](unsigned char c)
        {
            return static_cast<char>(std::tolower(c));
        });

    constexpr std::string_view kLuaSuffix = ".lua";
    if (cacheKey.size() >= kLuaSuffix.size() &&
        cacheKey.compare(cacheKey.size() - kLuaSuffix.size(), kLuaSuffix.size(), kLuaSuffix) == 0)
    {
        cacheKey.erase(cacheKey.size() - kLuaSuffix.size());
    }

    result.cacheKey     = std::move(cacheKey);
    result.relativePath = std::move(relativePath);
    return result;
}

bool LuaScriptResolveResult::Succeeded() const
{
    return error == LuaScriptResolveError::None;
}

LuaScriptResolver::LuaScriptResolver(std::filesystem::path scriptsRoot)
: scriptsRoot_(std::move(scriptsRoot))
{
    scriptsRoot_ = scriptsRoot_.lexically_normal();
}

const std::filesystem::path& LuaScriptResolver::ScriptsRoot() const
{
    return scriptsRoot_;
}

LuaScriptResolveResult LuaScriptResolver::ResolveModule(std::string_view moduleName) const
{
    std::string scriptPath(moduleName);
    std::replace(scriptPath.begin(), scriptPath.end(), '.', '/');
    return ResolveScript(scriptPath);
}

LuaScriptResolveResult LuaScriptResolver::ResolveScript(std::string_view scriptPath) const
{
    const LuaScriptPathResult normalized = NormalizeScriptPath(scriptPath);
    if (normalized.error != LuaScriptResolveError::None)
    {
        return MakeFailure(normalized.error);
    }

    return ResolveCandidate(scriptsRoot_, std::filesystem::path(normalized.relativePath));
}

} // namespace bahamut::lua
