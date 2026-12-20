#include "framework/test_matcher.h"

#include <regex>
#include <utility>

namespace bahamut::test
{

TestMatcher::TestMatcher(FilterConfig config)
: config_(std::move(config))
{
}

bool TestMatcher::ShouldSkipFile(const std::filesystem::path& filePath) const
{
    const std::string pathStr = filePath.generic_string();

    if (MatchesAnyPattern(pathStr, config_.excludePatterns))
    {
        return true;
    }

    if (!config_.includePatterns.empty() && !MatchesAnyPattern(pathStr, config_.includePatterns))
    {
        return true;
    }

    return false;
}

bool TestMatcher::ShouldSkipTest(const std::string& fullTestName) const
{
    if (!config_.includeFilters.empty() && !MatchesAnyPattern(fullTestName, config_.includeFilters))
    {
        return true;
    }

    return false;
}

bool TestMatcher::MatchesAnyPattern(const std::string& text, const std::vector<std::string>& patterns) const
{
    for (const auto& pattern : patterns)
    {
        if (std::regex regex(pattern); std::regex_search(text, regex))
        {
            return true;
        }
    }

    return false;
}

} // namespace bahamut::test
