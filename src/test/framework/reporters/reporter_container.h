#pragma once

#include "test_reporter.h"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

namespace bahamut::test
{

class ReporterContainer
{
public:
    explicit ReporterContainer(const std::string& outputFile = "");

    void OnSuiteStart(const TestSuite& suite) const;
    void OnSuiteEnd(const TestSuite& suite, std::chrono::milliseconds duration) const;
    void OnTestStart(const TestSuite& suite, const TestCase& testCase) const;
    void OnTestEnd(const TestResult& result) const;
    void OnTestSkipped(const TestSuite& suite, const TestCase& testCase) const;
    void OnRunComplete(std::chrono::milliseconds totalDuration) const;

private:
    std::vector<std::unique_ptr<TestReporter>> reporters_;
};

} // namespace bahamut::test
