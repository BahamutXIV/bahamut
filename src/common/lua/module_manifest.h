#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace bahamut::lua
{

// Returns ordered unique names, ignoring '#' comments and trailing slashes.
[[nodiscard]] std::vector<std::string> ParseModuleManifest(const std::string& manifestText);

// Reads init.txt then init.local.txt under modulesRoot; either file may be absent.
// The list is tracked order then local entries, and a duplicate keeps its first occurrence.
[[nodiscard]] std::vector<std::string> ReadModuleList(const std::filesystem::path& modulesRoot);

} // namespace bahamut::lua
