#include "ctrf_reporter.h"

#include "../enums/test_status.h"
#include "../test_case.h"
#include "../test_suite.h"
#include "json.h"

#include <fstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace bahamut::test
{
namespace
{

std::string_view StatusName(TestStatus status)
{
    switch (status)
    {
        case TestStatus::Passed:
            return "passed";
        case TestStatus::Failed:
            return "failed";
        case TestStatus::Skipped:
            return "skipped";
    }

    return "other";
}

bahamut::common::Json SuitePath(const std::string& suiteName)
{
    bahamut::common::Json path = bahamut::common::Json::array();
    std::size_t           start{};

    while (start < suiteName.size())
    {
        const std::size_t separator = suiteName.find("::", start);
        path.push_back(suiteName.substr(start, separator - start));
        if (separator == std::string::npos)
        {
            break;
        }
        start = separator + 2;
    }

    return path;
}

} // namespace

CtrfReporter::CtrfReporter(std::filesystem::path outputFile)
: outputFile_(std::move(outputFile))
, startTimeMs_(std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::system_clock::now().time_since_epoch())
                   .count())
{
}

void CtrfReporter::OnSuiteStart(const TestSuite& suite)
{
    (void)suite;
}

void CtrfReporter::OnSuiteEnd(const TestSuite& suite, std::chrono::milliseconds duration)
{
    (void)suite;
    (void)duration;
}

void CtrfReporter::OnTestStart(const TestSuite& suite, const TestCase& testCase)
{
    (void)suite;
    (void)testCase;
}

void CtrfReporter::OnTestEnd(const TestResult& result)
{
    results_.push_back(result);
}

void CtrfReporter::OnTestSkipped(const TestSuite& suite, const TestCase& testCase)
{
    results_.push_back({
        .suiteName    = suite.FullName(),
        .testName     = testCase.Name(),
        .status       = TestStatus::Skipped,
        .duration     = std::chrono::milliseconds(0),
        .errorMessage = {},
        .logs         = {},
        .filePath     = suite.SourceFile(),
        .attempts     = 1,
        .flaky        = false,
    });
}

void CtrfReporter::OnRunComplete(std::chrono::milliseconds totalDuration)
{
    std::ofstream output(outputFile_, std::ios::binary | std::ios::trunc);
    if (!output)
    {
        throw std::runtime_error("could not open CTRF output '" + outputFile_.string() + "'");
    }

    output << Serialize(results_, totalDuration, startTimeMs_);
    if (!output)
    {
        throw std::runtime_error("could not write CTRF output '" + outputFile_.string() + "'");
    }
}

std::string CtrfReporter::Serialize(
    const std::vector<TestResult>& results,
    std::chrono::milliseconds      totalDuration,
    std::int64_t                   startTimeMs)
{
    std::size_t passed{};
    std::size_t failed{};
    std::size_t skipped{};

    bahamut::common::Json tests = bahamut::common::Json::array();
    for (const TestResult& result : results)
    {
        switch (result.status)
        {
            case TestStatus::Passed:
                ++passed;
                break;
            case TestStatus::Failed:
                ++failed;
                break;
            case TestStatus::Skipped:
                ++skipped;
                break;
        }

        bahamut::common::Json test = {
            { "name", result.testName },
            { "status", StatusName(result.status) },
            { "duration", result.duration.count() },
        };
        if (!result.suiteName.empty())
        {
            test["suite"] = SuitePath(result.suiteName);
        }
        if (!result.filePath.empty())
        {
            test["filePath"] = result.filePath;
        }
        if (!result.errorMessage.empty())
        {
            test["message"] = result.errorMessage;
        }
        if (result.attempts > 1)
        {
            test["retries"] = result.attempts - 1;
        }
        if (result.flaky)
        {
            test["flaky"] = true;
        }
        if (!result.logs.empty())
        {
            test["extra"] = { { "logs", result.logs } };
        }
        tests.push_back(std::move(test));
    }

    const std::int64_t          stopTimeMs = startTimeMs + totalDuration.count();
    const bahamut::common::Json report     = {
        { "reportFormat", "CTRF" },
        { "specVersion", "0.0.0" },
        { "generatedBy", "bahamut_test" },
        { "results",
          {
              { "tool", { { "name", "bahamut_test" } } },
              { "summary",
                {
                    { "tests", results.size() },
                    { "passed", passed },
                    { "failed", failed },
                    { "pending", 0 },
                    { "skipped", skipped },
                    { "other", 0 },
                    { "start", startTimeMs },
                    { "stop", stopTimeMs },
                    { "duration", totalDuration.count() },
                } },
              { "tests", std::move(tests) },
          } },
    };

    return report.dump(2, ' ', false, bahamut::common::Json::error_handler_t::replace) + '\n';
}

} // namespace bahamut::test
