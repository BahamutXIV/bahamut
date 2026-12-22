#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string_view>
#include <thread>
#include <vector>

#include "harness/require.h"
#include "harness/temp_directory.h"
#include "lua/lua_filewatcher.h"

namespace
{
namespace fs = std::filesystem;

void WriteFile(const fs::path& path, std::string_view contents)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
}

std::vector<bahamut::lua::FileChangeEvent> DrainUntil(
    bahamut::lua::LuaFilewatcher&                                                 watcher,
    std::chrono::milliseconds                                                     timeout,
    const std::function<bool(const std::vector<bahamut::lua::FileChangeEvent>&)>& done)
{
    std::vector<bahamut::lua::FileChangeEvent> collected;
    const auto                                 deadline = std::chrono::steady_clock::now() + timeout;
    do
    {
        auto drained = watcher.DrainEvents();
        collected.insert(collected.end(), drained.begin(), drained.end());
        if (done(collected))
        {
            return collected;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    } while (std::chrono::steady_clock::now() < deadline);
    return collected;
}

TEST_CASE("Efsw file watcher reports Lua changes and filters non-Lua files", "[common][lua-filewatcher-efsw]")
{
    const bahamut::tests::harness::ProcessTempDirectory tempDirectory("lua_filewatcher_efsw_tests", "TestEfswReportsLuaChangesAndFiltersNonLua");
    const auto&                                         fixtureRoot = tempDirectory.Path();

    std::error_code errorCode;
    fs::path        root = fixtureRoot;
    fs::remove_all(root, errorCode);
    fs::create_directories(root, errorCode);
    {
        INFO("fixture create_directories failed: " << errorCode.message());
        REQUIRE(!errorCode);
    }

    // FSEvents reports resolved paths, and the macOS temp directory sits behind a symlink.
    root = fs::canonical(root);

    const fs::path luaFile = root / "watched.lua";
    const fs::path txtFile = root / "ignored.txt";

    bahamut::lua::LuaFilewatcher watcher(std::vector<fs::path>{ root });
    watcher.Start();

    WriteFile(luaFile, "-- v1\n");
    WriteFile(luaFile, "-- v2\n");
    WriteFile(txtFile, "not lua\n");

    auto events = DrainUntil(
        watcher,
        std::chrono::seconds(5),
        [&luaFile](const std::vector<bahamut::lua::FileChangeEvent>& soFar)
        {
            return std::any_of(
                soFar.begin(), soFar.end(), [&luaFile](const bahamut::lua::FileChangeEvent& event)
                {
                    return event.path == luaFile;
                });
        });

    watcher.Stop();
    fs::remove_all(root, errorCode);

    const bool sawLuaEvent = std::any_of(
        events.begin(), events.end(), [&luaFile](const bahamut::lua::FileChangeEvent& event)
        {
            return event.path == luaFile;
        });
    const bool sawTxtEvent = std::any_of(
        events.begin(), events.end(), [&txtFile](const bahamut::lua::FileChangeEvent& event)
        {
            return event.path == txtFile;
        });

    BAHAMUT_REQUIRE(sawLuaEvent, "efsw backend should report at least one event for the watched .lua file");
    BAHAMUT_REQUIRE(!sawTxtEvent, "efsw backend should never surface a non-.lua file on a lua-only root");
}

} // namespace
