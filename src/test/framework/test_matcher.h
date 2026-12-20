#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::test
{

struct FilterConfig
{
    std::vector<std::string>                includePatterns;
    std::vector<std::string>                excludePatterns;
    std::vector<std::string>                includeFilters;
    std::optional<std::vector<std::string>> luaFiles;
};

class TestMatcher
{
public:
    explicit TestMatcher(FilterConfig config);

    [[nodiscard]] bool ShouldSkipFile(const std::filesystem::path& filePath) const;
    [[nodiscard]] bool ShouldSkipTest(const std::string& fullTestName) const;

private:
    [[nodiscard]] bool MatchesAnyPattern(const std::string& text, const std::vector<std::string>& patterns) const;

    FilterConfig config_;
};

} // namespace bahamut::test
