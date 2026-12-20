#include "lua/module_manifest.h"

#include <fstream>
#include <sstream>
#include <unordered_set>

namespace bahamut::lua
{
namespace
{
namespace fs = std::filesystem;

constexpr const char* kManifestFileName      = "init.txt";
constexpr const char* kLocalManifestFileName = "init.local.txt";
constexpr const char* kTrimChars             = " \t\r\n";

[[nodiscard]] std::string ReadTextFile(const fs::path& path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file.is_open())
    {
        return {};
    }

    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

} // namespace

std::vector<std::string> ParseModuleManifest(const std::string& manifestText)
{
    std::vector<std::string>        names;
    std::unordered_set<std::string> seen;

    std::istringstream stream(manifestText);
    std::string        line;
    while (std::getline(stream, line))
    {
        const std::size_t comment = line.find('#');
        if (comment != std::string::npos)
        {
            line.erase(comment);
        }

        const std::size_t begin = line.find_first_not_of(kTrimChars);
        if (begin == std::string::npos)
        {
            continue;
        }
        const std::size_t end   = line.find_last_not_of(kTrimChars);
        std::string       entry = line.substr(begin, end - begin + 1);

        while (!entry.empty() && entry.back() == '/')
        {
            entry.pop_back();
        }
        if (entry.empty())
        {
            continue;
        }

        if (seen.insert(entry).second)
        {
            names.push_back(std::move(entry));
        }
    }

    return names;
}

std::vector<std::string> ReadModuleList(const fs::path& modulesRoot)
{
    // The newline keeps a tracked file without a final newline from fusing its last entry.
    const std::string text =
        ReadTextFile(modulesRoot / kManifestFileName) + "\n" + ReadTextFile(modulesRoot / kLocalManifestFileName);
    return ParseModuleManifest(text);
}

} // namespace bahamut::lua
