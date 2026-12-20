#include "framework/test_runner.h"

#include "fixtures/log_capture.h"
#include "framework/enums/test_status.h"
#include "framework/reporters/reporter_container.h"
#include "framework/reporters/test_reporter.h"
#include "framework/test_case.h"
#include "framework/test_suite.h"
#include "harness/test_lua_bindings.h"

#include <iostream>
#include <sstream>
#include <utility>

namespace bahamut::test
{
namespace
{

void AppendLines(std::vector<std::string>& lines, const std::string& text)
{
    std::istringstream stream(text);
    for (std::string line; std::getline(stream, line);)
    {
        if (!line.empty())
        {
            lines.push_back(std::move(line));
        }
    }
}

} // namespace

TestRunner::TestRunner(sol::state& lua, RunConfig config, ReporterContainer& reporters)
: lua_(lua)
, config_(std::move(config))
, reporters_(reporters)
, settingsScopes_(lua)
{
    RegisterTestBindings(lua_, settingsScopes_);
}

bool TestRunner::Execute(const TestSuite& rootSuite)
{
    RunResults results;

    const auto runStartTime = std::chrono::steady_clock::now();

    for (const auto& suite : rootSuite.ChildSuites())
    {
        const HookContext baseContext{};
        const auto        suiteResults = ExecuteSuite(suite, baseContext);

        results.total += suiteResults.total;
        results.passed += suiteResults.passed;
        results.failed += suiteResults.failed;
        results.skipped += suiteResults.skipped;

        if (suiteResults.failed > 0 && !config_.keepGoing)
        {
            std::cerr << "Stopping test execution due to failure (use --keep-going to continue)\n";
            break;
        }
    }

    const auto runEndTime    = std::chrono::steady_clock::now();
    const auto totalDuration = std::chrono::duration_cast<std::chrono::milliseconds>(runEndTime - runStartTime);

    reporters_.OnRunComplete(totalDuration);

    return results.failed == 0;
}

RunResults TestRunner::ExecuteSuite(const TestSuite& suite, HookContext context)
{
    auto suiteSettingsScope = settingsScopes_.BeginScope();

    RunResults results;
    const auto suiteStartTime = std::chrono::steady_clock::now();

    reporters_.OnSuiteStart(suite);

    if (suite.BeforeEachFunc().valid())
    {
        context.beforeEachHooks.push_back({ suite.BeforeEachFunc(), suite.Name() });
    }

    if (suite.AfterEachFunc().valid())
    {
        context.afterEachHooks.emplace_front(HookInfo{ suite.AfterEachFunc(), suite.Name() });
    }

    if (suite.SetupFunc().valid())
    {
        if (auto result = suite.SetupFunc()(); !result.valid())
        {
            const sol::error err = result;
            std::cerr << "Setup failed for " << suite.Name() << ": " << err.what() << '\n';

            ReportSetupTeardownFailure(suite, "setup()", std::string("Setup failed: ") + err.what());

            results.total++;
            results.failed++;
            return results;
        }
    }

    for (const auto& testCase : suite.TestCases())
    {
        if (testCase.IsSkipped())
        {
            results.total++;
            results.skipped++;
            reporters_.OnTestSkipped(suite, testCase);
            continue;
        }

        results.total++;

        if (ExecuteTestCase(testCase, context, suite))
        {
            results.passed++;
        }
        else
        {
            results.failed++;
            if (!config_.keepGoing)
            {
                break;
            }
        }
    }

    for (const auto& childSuite : suite.ChildSuites())
    {
        const auto childResults = ExecuteSuite(childSuite, context);
        results.total += childResults.total;
        results.passed += childResults.passed;
        results.failed += childResults.failed;
        results.skipped += childResults.skipped;

        if (childResults.failed > 0 && !config_.keepGoing)
        {
            break;
        }
    }

    if (suite.TeardownFunc().valid())
    {
        if (auto result = suite.TeardownFunc()(); !result.valid())
        {
            const sol::error err = result;
            std::cerr << "Teardown failed for " << suite.Name() << ": " << err.what() << '\n';

            ReportSetupTeardownFailure(suite, "teardown()", std::string("Teardown failed: ") + err.what());

            results.total++;
            results.failed++;
        }
    }

    const auto suiteEndTime  = std::chrono::steady_clock::now();
    const auto suiteDuration = std::chrono::duration_cast<std::chrono::milliseconds>(suiteEndTime - suiteStartTime);

    reporters_.OnSuiteEnd(suite, suiteDuration);

    return results;
}

void TestRunner::ReportSetupTeardownFailure(const TestSuite& suite, const std::string& functionName, const std::string& errorMessage) const
{
    const TestResult failure{
        .suiteName    = suite.FullName(),
        .testName     = functionName,
        .status       = TestStatus::Failed,
        .duration     = std::chrono::milliseconds(0),
        .errorMessage = errorMessage,
        .logs         = {},
        .filePath     = suite.SourceFile(),
        .attempts     = 1,
        .flaky        = false,
    };
    reporters_.OnTestEnd(failure);
}

bool TestRunner::ExecuteTestCase(const TestCase& testCase, const HookContext& context, const TestSuite& suite)
{
    reporters_.OnTestStart(suite, testCase);

    const auto startTime = std::chrono::steady_clock::now();

    TestStatus               status = TestStatus::Passed;
    std::string              errorMessage;
    std::vector<std::string> logs;
    std::size_t              attempts = 0;

    for (std::size_t attempt = 0; attempt <= config_.retries; ++attempt)
    {
        ++attempts;
        const LogCapture logCapture;
        {
            auto attemptSettingsScope = settingsScopes_.BeginScope();

            status = TestStatus::Passed;
            errorMessage.clear();

            if (auto hookError = RunBeforeHooks(context, testCase.Name()))
            {
                errorMessage = *hookError;
                status       = TestStatus::Failed;
            }

            if (status == TestStatus::Passed)
            {
                if (const auto& testFunc = testCase.TestFunc())
                {
                    try
                    {
                        sol::protected_function_result testResult = (*testFunc)();
                        if (!testResult.valid())
                        {
                            const sol::error err = testResult;
                            errorMessage         = err.what();
                            status               = TestStatus::Failed;
                        }
                    }
                    catch (const std::exception& e)
                    {
                        errorMessage = e.what();
                        status       = TestStatus::Failed;
                    }
                }
                else
                {
                    errorMessage = testCase.FailureMessage().empty() ? "Test loading or setup failed" : testCase.FailureMessage();
                    status       = TestStatus::Failed;
                }
            }

            if (auto hookError = RunAfterHooks(context, testCase.Name()); hookError && status == TestStatus::Passed)
            {
                errorMessage = *hookError;
                status       = TestStatus::Failed;
            }
        }
        lua_.collect_garbage();
        AppendLines(logs, logCapture.Text());
        if (status == TestStatus::Passed)
        {
            break;
        }
    }

    const auto endTime  = std::chrono::steady_clock::now();
    const auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime);

    const TestResult result{
        .suiteName    = suite.FullName(),
        .testName     = testCase.Name(),
        .status       = status,
        .duration     = duration,
        .errorMessage = errorMessage,
        .logs         = std::move(logs),
        .filePath     = suite.SourceFile(),
        .attempts     = attempts,
        .flaky        = status == TestStatus::Passed && attempts > 1,
    };

    reporters_.OnTestEnd(result);
    return status == TestStatus::Passed;
}

std::optional<std::string> TestRunner::RunBeforeHooks(const HookContext& context, const std::string& testName) const
{
    if (context.beforeEachHooks.empty())
    {
        return std::nullopt;
    }

    for (std::size_t i = 0; i < context.beforeEachHooks.size(); ++i)
    {
        const auto& info = context.beforeEachHooks[i];
        if (auto result = info.func(); !result.valid())
        {
            const sol::error err = result;
            std::cerr << "before_each[" << i << "] from '" << info.suiteName
                      << "' FAILED for test '" << testName << "': " << err.what() << '\n';
            return std::string("before_each from '") + info.suiteName + "' failed: " + err.what();
        }
    }

    return std::nullopt;
}

std::optional<std::string> TestRunner::RunAfterHooks(const HookContext& context, const std::string& testName) const
{
    // Every hook still runs after a failure so later hooks can clean up.
    std::optional<std::string> firstError;

    for (std::size_t i = 0; i < context.afterEachHooks.size(); ++i)
    {
        const auto& info = context.afterEachHooks[i];
        if (auto result = info.func(); !result.valid())
        {
            const sol::error err = result;
            std::cerr << "after_each[" << i << "] from '" << info.suiteName
                      << "' failed for test '" << testName << "': " << err.what() << '\n';
            if (!firstError)
            {
                firstError = std::string("after_each from '") + info.suiteName + "' failed: " + err.what();
            }
        }
    }

    return firstError;
}

} // namespace bahamut::test
