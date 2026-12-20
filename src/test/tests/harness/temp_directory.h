#pragma once

#include <filesystem>
#include <string_view>

namespace bahamut::tests::harness
{

class ProcessTempDirectory
{
public:
    ProcessTempDirectory(std::string_view familyName, std::string_view caseName);
    ~ProcessTempDirectory() noexcept;

    ProcessTempDirectory(const ProcessTempDirectory&)            = delete;
    ProcessTempDirectory& operator=(const ProcessTempDirectory&) = delete;
    ProcessTempDirectory(ProcessTempDirectory&& other) noexcept;
    ProcessTempDirectory& operator=(ProcessTempDirectory&& other) noexcept;

    [[nodiscard]] const std::filesystem::path& Path() const noexcept;

private:
    void Cleanup() noexcept;

    std::filesystem::path parentPath_;
    std::filesystem::path casePath_;
};

} // namespace bahamut::tests::harness
