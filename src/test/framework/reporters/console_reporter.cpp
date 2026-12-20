#include "console_reporter.h"

#include "../enums/test_status.h"
#include "../test_case.h"
#include "../test_suite.h"

#include <iostream>
#include <sstream>
#include <string_view>

namespace bahamut::test
{
namespace
{

constexpr const char* kAnsiReset  = "\033[0m";
constexpr const char* kAnsiGreen  = "\033[32m";
constexpr const char* kAnsiRed    = "\033[31m";
constexpr const char* kAnsiYellow = "\033[33m";

std::string formatDuration(std::chrono::milliseconds ms)
{
    std::ostringstream out;
    if (ms.count() < 1000)
    {
        out << ms.count() << " ms";
    }
    else
    {
        out.precision(3);
        out << std::fixed << (ms.count() / 1000.0) << " s";
    }
    return out.str();
}

std::string pluralize(std::size_t count, const std::string& word)
{
    std::ostringstream out;
    out << count << ' ' << word;
    if (count != 1)
    {
        out << 's';
    }
    return out.str();
}

} // namespace

void ConsoleReporter::OnSuiteStart(const TestSuite& suite)
{
    (void)suite;
}

void ConsoleReporter::OnSuiteEnd(const TestSuite& suite, std::chrono::milliseconds duration)
{
    (void)suite;
    (void)duration;
}

void ConsoleReporter::OnTestStart(const TestSuite& suite, const TestCase& testCase)
{
    std::cout << kAnsiGreen << "[ RUN      ]" << kAnsiReset << ' '
              << suite.FullName() << "::" << testCase.Name() << '\n';
}

void ConsoleReporter::OnTestSkipped(const TestSuite& suite, const TestCase& testCase)
{
    (void)suite;
    (void)testCase;
    skippedTests_++;
}

void ConsoleReporter::OnTestEnd(const TestResult& result)
{
    totalTests_++;

    const char* label = " UNKNOWN  ";
    const char* color = kAnsiReset;

    switch (result.status)
    {
        case TestStatus::Passed:
            label = "       OK ";
            color = kAnsiGreen;
            passedTests_++;
            break;
        case TestStatus::Failed:
            label = "  FAILED  ";
            color = kAnsiRed;
            failedTests_++;
            failedResults_.push_back(result);
            break;
        case TestStatus::Skipped:
            label = " SKIPPED  ";
            color = kAnsiYellow;
            skippedTests_++;
            break;
    }

    std::cout << color << '[' << label << ']' << kAnsiReset << ' '
              << result.suiteName << "::" << result.testName
              << " (" << formatDuration(result.duration) << ")\n";

    if (result.status == TestStatus::Failed && !result.errorMessage.empty())
    {
        std::cout << kAnsiRed << "  Error: " << result.errorMessage << kAnsiReset << '\n';
    }

    if (!result.logs.empty() && result.status == TestStatus::Failed)
    {
        std::cout << "  Test logs:\n";
        for (const auto& log : result.logs)
        {
            std::string_view view(log);
            if (const auto end = view.find_last_not_of(" \t\r\n"); end != std::string_view::npos)
            {
                view = view.substr(0, end + 1);
                std::cout << "    " << view << '\n';
            }
        }
    }
}

void ConsoleReporter::OnRunComplete(std::chrono::milliseconds totalDuration)
{
    std::cout << kAnsiGreen << "[==========]" << kAnsiReset << ' '
              << pluralize(totalTests_, "test") << " ran. ("
              << formatDuration(totalDuration) << " total)\n";

    if (passedTests_ > 0)
    {
        std::cout << kAnsiGreen << "[  PASSED  ]" << kAnsiReset << ' ' << pluralize(passedTests_, "test") << ".\n";
    }

    if (skippedTests_ > 0)
    {
        std::cout << kAnsiYellow << "[ SKIPPED  ]" << kAnsiReset << ' ' << pluralize(skippedTests_, "test") << ".\n";
    }

    if (failedTests_ > 0)
    {
        std::cout << kAnsiRed << "[  FAILED  ]" << kAnsiReset << ' '
                  << pluralize(failedTests_, "test") << ", listed below:\n";

        for (const auto& failure : failedResults_)
        {
            std::cout << kAnsiRed << "[  FAILED  ]" << kAnsiReset << ' '
                      << failure.suiteName << "::" << failure.testName << '\n';
        }
    }
}

} // namespace bahamut::test
