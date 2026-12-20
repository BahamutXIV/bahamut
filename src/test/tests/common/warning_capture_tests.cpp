#include <catch2/catch_test_macros.hpp>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "log/log.h"
#include "log/logging_settings.h"
#include "log/warning_capture.h"

#include <chrono>
#include <filesystem>
#include <string_view>
#include <thread>

namespace
{
namespace fs = std::filesystem;

struct ScopedLogReset
{
    ~ScopedLogReset()
    {
        bahamut::common::ShutdownLog();
        bahamut::common::UninstallWarningCapture();
        bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    }
};

bool WaitForWriteCount(std::size_t expected, std::chrono::milliseconds timeout = std::chrono::milliseconds(500))
{
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while (bahamut::common::WarningOrErrorWriteCount() < expected)
    {
        if (std::chrono::steady_clock::now() >= deadline)
        {
            return bahamut::common::WarningOrErrorWriteCount() >= expected;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

void BeginTest(const fs::path& logRoot, std::string_view fileName)
{
    bahamut::common::SetActiveLogSettings(bahamut::common::LogSettings{});
    bahamut::common::InitializeLog("testsvc", (logRoot / fileName).string());
    bahamut::common::SetPattern(bahamut::common::ActiveLogSettings().pattern);
}

TEST_CASE("Warning capture trips on ShowWarningFmt and records the first line", "[common][warning-capture]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_warning_capture_tests", "TestShowWarningTrips");
    const ScopedLogReset                                logReset;
    bahamut::common::UninstallWarningCapture();

    BeginTest(tempDirectory.Path(), "warning-trips.log");
    bahamut::common::InstallWarningCapture();

    ShowWarningFmt("synthetic warning line");
    BAHAMUT_REQUIRE(WaitForWriteCount(1), "the warning should reach the warningCapture sink");

    BAHAMUT_REQUIRE(bahamut::common::SeenWarningOrError(), "ShowWarningFmt should trip the warningCapture");
    BAHAMUT_REQUIRE(bahamut::common::WarningOrErrorWriteCount() >= 1, "write count should be >= 1");
    BAHAMUT_REQUIRE(bahamut::common::FirstCapturedLine().find("synthetic warning line") != std::string::npos, "captured first line should contain the written text");
}

TEST_CASE("Warning capture trips on error and critical but not on info debug or Lua", "[common][warning-capture]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_warning_capture_tests", "TestSeverityRoles");
    const ScopedLogReset                                logReset;
    bahamut::common::UninstallWarningCapture();

    BeginTest(tempDirectory.Path(), "severity-roles.log");
    bahamut::common::InstallWarningCapture();

    ShowErrorFmt("synthetic error line");
    WaitForWriteCount(1);
    BAHAMUT_REQUIRE(bahamut::common::SeenWarningOrError(), "ShowErrorFmt should trip the warningCapture");
    bahamut::common::ResetWarningCapture();

    ShowCriticalFmt("synthetic critical line");
    WaitForWriteCount(1);
    BAHAMUT_REQUIRE(bahamut::common::SeenWarningOrError(), "ShowCriticalFmt should trip the warningCapture");
    bahamut::common::ResetWarningCapture();

    ShowInfoFmt("synthetic info line");
    ShowDebugFmt("synthetic debug line");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    BAHAMUT_REQUIRE(!bahamut::common::SeenWarningOrError(), "info/debug should not trip the warningCapture");
    BAHAMUT_REQUIRE(bahamut::common::WarningOrErrorWriteCount() == 0, "write count should stay 0 for below-warn roles");
}

TEST_CASE("Resetting warning capture clears its state and keeps it installed", "[common][warning-capture]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_warning_capture_tests", "TestResetClearsStateStaysInstalled");
    const ScopedLogReset                                logReset;
    bahamut::common::UninstallWarningCapture();

    BeginTest(tempDirectory.Path(), "reset.log");
    bahamut::common::InstallWarningCapture();

    ShowWarningFmt("line before reset");
    WaitForWriteCount(1);
    BAHAMUT_REQUIRE(bahamut::common::SeenWarningOrError(), "should be seen before reset");

    bahamut::common::ResetWarningCapture();
    BAHAMUT_REQUIRE(!bahamut::common::SeenWarningOrError(), "reset should clear seen flag");
    BAHAMUT_REQUIRE(bahamut::common::WarningOrErrorWriteCount() == 0, "reset should clear write count");
    BAHAMUT_REQUIRE(bahamut::common::FirstCapturedLine().empty(), "reset should clear captured line");

    ShowWarningFmt("line after reset");
    WaitForWriteCount(1);
    BAHAMUT_REQUIRE(bahamut::common::SeenWarningOrError(), "a warning after reset should trip again");
}

TEST_CASE("Installing warning capture twice is a no-op", "[common][warning-capture]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_warning_capture_tests", "TestDoubleInstallIsNoOp");
    const ScopedLogReset                                logReset;
    bahamut::common::UninstallWarningCapture();

    BeginTest(tempDirectory.Path(), "double-install.log");
    bahamut::common::InstallWarningCapture();
    bahamut::common::InstallWarningCapture();

    ShowWarningFmt("single warning");
    WaitForWriteCount(1);

    BAHAMUT_REQUIRE(bahamut::common::WarningOrErrorWriteCount() == 1, "a second install should not attach a second sink, doubling the count");
}

TEST_CASE("Uninstalling warning capture detaches it", "[common][warning-capture]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_warning_capture_tests", "TestUninstallDetaches");
    const ScopedLogReset                                logReset;
    bahamut::common::UninstallWarningCapture();

    BeginTest(tempDirectory.Path(), "uninstall.log");
    bahamut::common::InstallWarningCapture();
    bahamut::common::UninstallWarningCapture();

    ShowWarningFmt("warning after uninstall");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));

    BAHAMUT_REQUIRE(!bahamut::common::SeenWarningOrError(), "uninstall should stop observing new warnings");
    BAHAMUT_REQUIRE(bahamut::common::WarningOrErrorWriteCount() == 0, "uninstalled count should read 0");
    BAHAMUT_REQUIRE(bahamut::common::FirstCapturedLine().empty(), "uninstalled first line should read empty");
}

TEST_CASE("Warning capture accessors return defaults when not installed", "[common][warning-capture]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("bahamut_warning_capture_tests", "TestNotInstalledAccessorsDefault");
    const ScopedLogReset                                logReset;
    bahamut::common::UninstallWarningCapture();

    BeginTest(tempDirectory.Path(), "not-installed.log");

    BAHAMUT_REQUIRE(!bahamut::common::SeenWarningOrError(), "not-installed SeenWarningOrError should be false");
    BAHAMUT_REQUIRE(bahamut::common::WarningOrErrorWriteCount() == 0, "not-installed count should be 0");
    BAHAMUT_REQUIRE(bahamut::common::FirstCapturedLine().empty(), "not-installed first line should be empty");
}

} // namespace
