#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <vector>

namespace bahamut::test
{

enum class TestStatus : std::uint8_t;
class TestSuite;
class TestCase;

struct TestResult
{
    std::string               suiteName;
    std::string               testName;
    TestStatus                status;
    std::chrono::milliseconds duration;
    std::string               errorMessage;
    std::vector<std::string>  logs;
    std::string               filePath;
    std::size_t               attempts = 1;
    bool                      flaky    = false;
};

class TestReporter
{
public:
    TestReporter()          = default;
    virtual ~TestReporter() = default;

    TestReporter(const TestReporter&)            = delete;
    TestReporter& operator=(const TestReporter&) = delete;
    TestReporter(TestReporter&&)                 = delete;
    TestReporter& operator=(TestReporter&&)      = delete;

    virtual void OnSuiteStart(const TestSuite& suite)                                   = 0;
    virtual void OnSuiteEnd(const TestSuite& suite, std::chrono::milliseconds duration) = 0;

    virtual void OnTestStart(const TestSuite& suite, const TestCase& testCase)   = 0;
    virtual void OnTestEnd(const TestResult& result)                             = 0;
    virtual void OnTestSkipped(const TestSuite& suite, const TestCase& testCase) = 0;

    virtual void OnRunComplete(std::chrono::milliseconds totalDuration) = 0;
};

} // namespace bahamut::test
