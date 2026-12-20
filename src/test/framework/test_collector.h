#pragma once

#include "framework/test_matcher.h"
#include "framework/test_suite.h"

#include <sol/sol.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::test
{

class ReporterContainer;

class TestCollector
{
public:
    TestCollector(
        sol::state&           lua,
        std::filesystem::path suitesPath,
        const FilterConfig&   filters,
        ReporterContainer&    reporters);

    [[nodiscard]] std::size_t      TotalTests() const;
    [[nodiscard]] std::size_t      TotalSuites() const;
    [[nodiscard]] const TestSuite& RootSuite() const;
    [[nodiscard]] bool             HasErrors() const;

private:
    [[nodiscard]] std::vector<std::filesystem::path> CollectTestFiles() const;
    [[nodiscard]] bool                               ShouldLoadTests(const std::filesystem::path& filePath) const;
    void                                             LoadTestFile(const std::filesystem::path& filePath);
    void                                             RegisterTestFramework();
    void                                             CountTestsAndSuites();
    void                                             CountSuite(const TestSuite& suite, int depth);

    sol::state&                             lua_;
    std::filesystem::path                   suitesPath_;
    TestSuite                               rootSuite_;
    TestSuite*                              currentSuite_;
    TestMatcher                             matcher_;
    ReporterContainer&                      reporters_;
    std::string                             currentFile_;
    std::optional<sol::environment>         currentEnvironment_;
    std::size_t                             totalTests_{ 0 };
    std::size_t                             totalSuites_{ 0 };
    std::optional<std::vector<std::string>> luaFiles_;
    bool                                    registerTests_{ true };
    bool                                    hasErrors_{ false };
};

} // namespace bahamut::test
