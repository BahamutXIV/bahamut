#include "temp_directory.h"

#include <string>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace bahamut::tests::harness
{

ProcessTempDirectory::ProcessTempDirectory(std::string_view familyName, std::string_view caseName)
{
#ifdef _WIN32
    const auto processId = GetCurrentProcessId();
#else
    const auto processId = getpid();
#endif
    parentPath_ = std::filesystem::temp_directory_path() / (std::string(familyName) + "_" + std::to_string(processId));
    casePath_   = parentPath_ / std::string(caseName);
    std::filesystem::remove_all(casePath_);
    std::filesystem::create_directories(casePath_);
}

ProcessTempDirectory::~ProcessTempDirectory() noexcept
{
    Cleanup();
}

ProcessTempDirectory::ProcessTempDirectory(ProcessTempDirectory&& other) noexcept
: parentPath_(std::move(other.parentPath_))
, casePath_(std::exchange(other.casePath_, {}))
{
}

ProcessTempDirectory& ProcessTempDirectory::operator=(ProcessTempDirectory&& other) noexcept
{
    if (this != &other)
    {
        Cleanup();
        parentPath_ = std::move(other.parentPath_);
        casePath_   = std::exchange(other.casePath_, {});
    }
    return *this;
}

const std::filesystem::path& ProcessTempDirectory::Path() const noexcept
{
    return casePath_;
}

void ProcessTempDirectory::Cleanup() noexcept
{
    if (casePath_.empty())
    {
        return;
    }
    std::error_code errorCode;
    std::filesystem::remove_all(casePath_, errorCode);
    std::filesystem::remove(parentPath_, errorCode);
}

} // namespace bahamut::tests::harness
