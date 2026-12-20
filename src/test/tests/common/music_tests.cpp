#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include <sol/sol.hpp>

#include "data/enums/music.h"
#include "lua/lua_host.h"

namespace
{

using bahamut::FindMusicSongIdRecord;
using bahamut::kMusicSongIdRecords;
using bahamut::MusicSongId;

TEST_CASE("Music catalog covers every song id", "[common][music]")
{
    STATIC_REQUIRE((std::is_same_v<std::underlying_type_t<MusicSongId>, std::uint16_t>));
    REQUIRE(kMusicSongIdRecords.size() == 110);
    for (std::size_t index = 0; index < kMusicSongIdRecords.size(); ++index)
    {
        const auto id = static_cast<std::uint16_t>(kMusicSongIdRecords[index].id);
        INFO(index);
        CHECK(id == index);
        CHECK(FindMusicSongIdRecord(kMusicSongIdRecords[index].id) == &kMusicSongIdRecords[index]);
        CHECK(id < 110);
        if (index > 0)
        {
            CHECK(kMusicSongIdRecords[index - 1].id < kMusicSongIdRecords[index].id);
        }
    }
    CHECK(FindMusicSongIdRecord(static_cast<MusicSongId>(110)) == nullptr);
    CHECK(FindMusicSongIdRecord(static_cast<MusicSongId>(65535)) == nullptr);
}

TEST_CASE("Music catalog names and evidence match the pinned ids", "[common][music]")
{
    CHECK(static_cast<std::uint16_t>(MusicSongId::TheForestsPulse) == 13);
    CHECK(static_cast<std::uint16_t>(MusicSongId::WhisperOfTheLand) == 57);
    CHECK(static_cast<std::uint16_t>(MusicSongId::BoDown) == 64);
    CHECK(static_cast<std::uint16_t>(MusicSongId::EorzeaDeChocobo) == 83);
    CHECK(static_cast<std::uint16_t>(MusicSongId::TheRidersBoon) == 98);
    CHECK(static_cast<std::uint16_t>(MusicSongId::AgentOfInquiry) == 109);

    struct ExpectedName
    {
        std::uint16_t    id;
        std::string_view title;
    };

    constexpr ExpectedName expected[] = {
        { 0, "Empty resource" },
        { 7, "Stream-less resource" },
        { 13, "The Forest's Pulse" },
        { 20, "Unidentified" },
        { 57, "Whisper of the Land" },
        { 64, "Bo-down" },
        { 75, "All Saint's Wake" },
        { 83, "Eorzea de Chocobo" },
        { 96, "Unidentified" },
        { 98, "The Rider's Boon" },
        { 109, "Agent of Inquiry" },
    };
    for (const auto& row : expected)
    {
        const auto* record = FindMusicSongIdRecord(static_cast<MusicSongId>(row.id));
        INFO(row.id);
        REQUIRE(record != nullptr);
        CHECK(record->title == row.title);
    }
    for (const auto& record : kMusicSongIdRecords)
    {
        const auto id = static_cast<std::uint16_t>(record.id);
        INFO(id);
        const bool             special      = id == 0 || id == 7 || id == 30 || id == 31 || id == 32;
        const std::string_view expectedTier = special || id == 20 || id == 96 ? "Observed" : "Inferred";
        CHECK(record.emptyOrStreamless == (special ? 1U : 0U));
        CHECK(record.evidenceTier == expectedTier);
    }
}

TEST_CASE("Music catalog matches the Lua catalog", "[common][music]")
{
    bahamut::lua::LuaHost host(std::filesystem::current_path() / "scripts");
    REQUIRE(host.PreloadGlobalScript().Succeeded());
    sol::state_view state(host.RawState());
    REQUIRE(state["bahamut"]["musicSong"].is<sol::table>());
    const sol::table           songs = state["bahamut"]["musicSong"];
    std::vector<std::uint16_t> luaIds;
    for (const auto& pair : songs)
    {
        REQUIRE(pair.first.is<std::string>());
        REQUIRE(pair.second.is<double>());
        luaIds.push_back(static_cast<std::uint16_t>(pair.second.as<double>()));
    }
    CHECK(luaIds.size() == 110);
    for (const auto& record : kMusicSongIdRecords)
    {
        const auto id = static_cast<std::uint16_t>(record.id);
        INFO(id);
        CHECK(std::count(luaIds.begin(), luaIds.end(), id) == 1);
    }
}

} // namespace
