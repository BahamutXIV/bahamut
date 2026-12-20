#include "reporter_container.h"

#include "console_reporter.h"
#include "ctrf_reporter.h"

#include <filesystem>
#include <stdexcept>

namespace bahamut::test
{

ReporterContainer::ReporterContainer(const std::string& outputFile)
{
    reporters_.push_back(std::make_unique<ConsoleReporter>());

    if (!outputFile.empty())
    {
        const std::filesystem::path path(outputFile);
        if (path.extension() != ".json")
        {
            throw std::invalid_argument("CTRF output path must use the .json extension");
        }
        reporters_.push_back(std::make_unique<CtrfReporter>(path));
    }
}

void ReporterContainer::OnSuiteStart(const TestSuite& suite) const
{
    for (const auto& reporter : reporters_)
    {
        reporter->OnSuiteStart(suite);
    }
}

void ReporterContainer::OnSuiteEnd(const TestSuite& suite, std::chrono::milliseconds duration) const
{
    for (const auto& reporter : reporters_)
    {
        reporter->OnSuiteEnd(suite, duration);
    }
}

void ReporterContainer::OnTestStart(const TestSuite& suite, const TestCase& testCase) const
{
    for (const auto& reporter : reporters_)
    {
        reporter->OnTestStart(suite, testCase);
    }
}

void ReporterContainer::OnTestEnd(const TestResult& result) const
{
    for (const auto& reporter : reporters_)
    {
        reporter->OnTestEnd(result);
    }
}

void ReporterContainer::OnTestSkipped(const TestSuite& suite, const TestCase& testCase) const
{
    for (const auto& reporter : reporters_)
    {
        reporter->OnTestSkipped(suite, testCase);
    }
}

void ReporterContainer::OnRunComplete(std::chrono::milliseconds totalDuration) const
{
    for (const auto& reporter : reporters_)
    {
        reporter->OnRunComplete(totalDuration);
    }
}

} // namespace bahamut::test
