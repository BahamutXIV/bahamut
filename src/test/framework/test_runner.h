#pragma once

#include "framework/test_matcher.h"
#include "framework/test_settings.h"

#include <sol/sol.hpp>

#include <chrono>
#include <cstddef>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace bahamut::test
{

class ReporterContainer;
class TestCase;
class TestSuite;

struct RunConfig
{
    bool         keepGoing{ false };
    std::size_t  retries{ 0 };
    std::string  output;
    FilterConfig filters;
};

struct RunResults
{
    std::size_t total{ 0 };
    std::size_t passed{ 0 };
    std::size_t failed{ 0 };
    std::size_t skipped{ 0 };
};

struct HookInfo
{
    sol::protected_function func;
    std::string             suiteName;
};

struct HookContext
{
    std::vector<HookInfo> beforeEachHooks;
    std::deque<HookInfo>  afterEachHooks;
};

class TestRunner
{
public:
    TestRunner(sol::state& lua, RunConfig config, ReporterContainer& reporters);

    [[nodiscard]] bool Execute(const TestSuite& rootSuite);

private:
    RunResults                 ExecuteSuite(const TestSuite& suite, HookContext context);
    void                       ReportSetupTeardownFailure(const TestSuite& suite, const std::string& functionName, const std::string& errorMessage) const;
    bool                       ExecuteTestCase(const TestCase& testCase, const HookContext& context, const TestSuite& suite);
    std::optional<std::string> RunBeforeHooks(const HookContext& context, const std::string& testName) const;
    std::optional<std::string> RunAfterHooks(const HookContext& context, const std::string& testName) const;

    sol::state&          lua_;
    RunConfig            config_;
    ReporterContainer&   reporters_;
    SettingsScopeManager settingsScopes_;
};

} // namespace bahamut::test
