#pragma once

#include "test_reporter.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace bahamut::test
{

class CtrfReporter final : public TestReporter
{
public:
    explicit CtrfReporter(std::filesystem::path outputFile);

    void OnSuiteStart(const TestSuite& suite) override;
    void OnSuiteEnd(const TestSuite& suite, std::chrono::milliseconds duration) override;
    void OnTestStart(const TestSuite& suite, const TestCase& testCase) override;
    void OnTestEnd(const TestResult& result) override;
    void OnTestSkipped(const TestSuite& suite, const TestCase& testCase) override;
    void OnRunComplete(std::chrono::milliseconds totalDuration) override;

    [[nodiscard]] static std::string Serialize(
        const std::vector<TestResult>& results,
        std::chrono::milliseconds      totalDuration,
        std::int64_t                   startTimeMs);

private:
    std::filesystem::path   outputFile_;
    std::vector<TestResult> results_;
    std::int64_t            startTimeMs_{};
};

} // namespace bahamut::test
