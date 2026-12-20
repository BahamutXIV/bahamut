#pragma once

#include "test_reporter.h"

#include <chrono>
#include <vector>

namespace bahamut::test
{

class ConsoleReporter final : public TestReporter
{
public:
    void OnSuiteStart(const TestSuite& suite) override;
    void OnSuiteEnd(const TestSuite& suite, std::chrono::milliseconds duration) override;
    void OnTestStart(const TestSuite& suite, const TestCase& testCase) override;
    void OnTestEnd(const TestResult& result) override;
    void OnTestSkipped(const TestSuite& suite, const TestCase& testCase) override;
    void OnRunComplete(std::chrono::milliseconds totalDuration) override;

private:
    std::size_t             totalTests_{};
    std::size_t             passedTests_{};
    std::size_t             failedTests_{};
    std::size_t             skippedTests_{};
    std::vector<TestResult> failedResults_;
};

} // namespace bahamut::test
