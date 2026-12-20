#include <catch2/catch_test_macros.hpp>

#include "harness/lua_content_behavior_harness.h"
#include "harness/require.h"
#include "harness/starter_actions.h"

#include "actor/static_actors.h"
#include "actor/system_actor_spawn.h"
#include "harness/character_interface_database.h"
#include "inventory/item_persistence.h"
#include "ipc.h"
#include "lua/lua_host.h"
#include "lua/lua_host_runtime.h"
#include "protocol/byte_buffer.h"
#include "protocol/game/s2c/0x000d_set_weather.h"
#include "protocol/opcodes.h"
#include "protocol/sub_packet.h"
#include "quest_journal.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace
{

using bahamut::tests::harness::MakePlayerSession;
using bahamut::tests::harness::WeatherCommandTail;

[[nodiscard]] bool Contains(std::string_view text, std::string_view value)
{
    return text.find(value) != std::string_view::npos;
}

[[nodiscard]] bahamut::map::MapRuntimeResult ProcessClientSubPacket(
    bahamut::map::MapRuntime&           runtime,
    const bahamut::protocol::SubPacket& subPacket)
{
    std::optional<std::vector<std::uint8_t>> bytes = bahamut::protocol::SerializeSubPacket(subPacket);
    if (!bytes.has_value())
    {
        return bahamut::map::MapRuntimeResult{};
    }

    return runtime.ProcessClientPacketStream(*bytes);
}

[[nodiscard]] std::optional<bahamut::protocol::SubPacket> BuildLanguageCodePacket(
    std::uint32_t sessionId,
    std::uint32_t languageCode)
{
    bahamut::protocol::ByteWriter payload(8);
    if (!payload.WriteUInt32(0) || !payload.WriteUInt32(languageCode))
    {
        return std::nullopt;
    }

    return bahamut::protocol::MakeGameMessageSubPacket(
        static_cast<std::uint16_t>(bahamut::protocol::MapClientOpcode::Login),
        sessionId,
        payload.Bytes());
}

[[nodiscard]] std::optional<std::uint64_t> ReadUInt64Payload(
    const bahamut::protocol::SubPacket& packet)
{
    bahamut::protocol::ByteReader reader(packet.payload);
    return reader.ReadUInt64();
}

[[nodiscard]] std::size_t CountWeatherPacketsForTarget(
    const std::vector<bahamut::protocol::SubPacket>& packets,
    std::uint32_t                                    targetId,
    std::uint64_t                                    expectedPayload)
{
    std::size_t count = 0;
    for (const bahamut::protocol::SubPacket& packet : packets)
    {
        std::optional<std::uint16_t> opcode  = packet.GameOpcode();
        std::optional<std::uint64_t> payload = ReadUInt64Payload(packet);
        if (packet.header.targetId == targetId && opcode.has_value() && *opcode == static_cast<std::uint16_t>(bahamut::protocol::MapServerOpcode::SetWeather) && payload.has_value() && *payload == expectedPayload)
        {
            ++count;
        }
    }

    return count;
}

void AddLoadedItemPackages(bahamut::map::CharacterCore& character)
{
    for (std::uint16_t packageId : bahamut::map::kCharacterLoadedItemPackages)
    {
        bahamut::map::CharacterItemPackage itemPackage;
        itemPackage.packageId = packageId;
        character.itemPackages.push_back(std::move(itemPackage));
    }
}

[[nodiscard]] bool HasAnyItemChangeCall(const bahamut::tests::harness::CharacterInterfaceDatabase& dbInterface)
{
    return !dbInterface.callsMatching(bahamut::map::kInsertServerItemSql).empty() ||
           !dbInterface.callsMatching(bahamut::map::kDeleteCharacterInventoryItemSql).empty() ||
           !dbInterface.callsMatching(bahamut::map::kUpdateServerItemQuantitySql).empty() ||
           !dbInterface.callsMatching(bahamut::map::kUpdateCharacterInventorySlotSql).empty();
}

TEST_CASE("Lua host diagnostics carry the hook context", "[map][lua-content-behavior]")
{
    bahamut::lua::LuaHost host(
        std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "missing_player_scripts");
    bahamut::map::LuaHostMapRuntime runtime(host);

    bahamut::map::MapSession          session = MakePlayerSession();
    bahamut::map::MapLuaRuntimeStatus status =
        runtime.CallPlayerHook(
            bahamut::map::MapLuaHookKind::OnLogin,
            session,
            23001,
            "sea0Field01");

    BAHAMUT_REQUIRE(!status.Succeeded(), "Lua diagnostics should fail missing non-optional player hook");
    BAHAMUT_REQUIRE(status.error == bahamut::map::MapLuaRuntimeError::HookFailed, "Lua diagnostics should report hook failure");
    BAHAMUT_REQUIRE(Contains(status.message, "failed to load Lua hook script"), "Lua diagnostics should name the failing phase");
    BAHAMUT_REQUIRE(Contains(status.message, "hook=OnLogin"), "Lua diagnostics should name the hook kind");
    BAHAMUT_REQUIRE(Contains(status.message, "session=256"), "Lua diagnostics should include session id");
    BAHAMUT_REQUIRE(Contains(status.message, "character=256"), "Lua diagnostics should include character id");
    BAHAMUT_REQUIRE(Contains(status.message, "zone=23001"), "Lua diagnostics should include zone id");
    BAHAMUT_REQUIRE(Contains(status.message, "zoneName=sea0Field01"), "Lua diagnostics should include zone name");
    BAHAMUT_REQUIRE(Contains(status.message, "script=globals/player"), "Lua diagnostics should include script path");
    BAHAMUT_REQUIRE(Contains(status.message, "function=onLogin"), "Lua diagnostics should include function name");
}

TEST_CASE("Zone-wide weather broadcasts to every player in the zone", "[map][lua-content-behavior]")
{
    bahamut::map::MapSession fixtureSession = MakePlayerSession();
    AddLoadedItemPackages(*fixtureSession.character);
    bahamut::tests::harness::ScopedCharacterInterfaceDatabase characterInterface(*fixtureSession.character);
    bahamut::map::CharacterCore                               secondCharacter = *fixtureSession.character;
    secondCharacter.id                                                        = 0x101;
    secondCharacter.name                                                      = "Second";
    characterInterface.db.AddCharacter(std::move(secondCharacter));

    bahamut::map::ZoneRegistry zoneRegistry = bahamut::tests::harness::MakeZoneRegistry();
    bahamut::lua::LuaHost      host(bahamut::tests::harness::WeatherScriptsRoot());

    const std::uint32_t commandActorId =
        bahamut::map::kStaticActorIdBase | 0x00007001U;
    std::vector<bahamut::map::MapLuaStaticActorEntry> staticActors =
        bahamut::tests::harness::BuildCommandActors(commandActorId, "WeatherCommand");
    BAHAMUT_REQUIRE(!staticActors.empty(), "Weather behavior command actor should build");

    bahamut::map::LuaHostMapRuntime luaRuntime(host, std::move(staticActors), {});
    bahamut::map::SeededMapRuntime  runtime(zoneRegistry, luaRuntime);

    bahamut::ipc::SessionBegin                  beginFirst{ 0x100, true };
    std::optional<bahamut::protocol::SubPacket> loginFirst =
        BuildLanguageCodePacket(0x100, 1);
    bahamut::ipc::SessionBegin                  beginSecond{ 0x101, true };
    std::optional<bahamut::protocol::SubPacket> loginSecond =
        BuildLanguageCodePacket(0x101, 1);
    const std::vector<std::uint8_t> weatherTail =
        WeatherCommandTail(
            bahamut::protocol::map::kSetWeatherDalamudThunder,
            7,
            true);
    std::optional<bahamut::protocol::SubPacket> eventStart =
        bahamut::tests::harness::BuildEventStartPacket(0x100, 0x100, commandActorId, 0x410, 0x510, 0, "commandContent", weatherTail);
    BAHAMUT_REQUIRE((loginFirst.has_value() && loginSecond.has_value() && eventStart.has_value()), "Weather behavior packets should build");

    bahamut::map::MapRuntimeResult beginFirstResult =
        runtime.ProcessSessionBegin(beginFirst);
    bahamut::map::MapRuntimeResult loginFirstResult =
        ProcessClientSubPacket(runtime, *loginFirst);
    bahamut::map::MapRuntimeResult beginSecondResult =
        runtime.ProcessSessionBegin(beginSecond);
    bahamut::map::MapRuntimeResult loginSecondResult =
        ProcessClientSubPacket(runtime, *loginSecond);
    bahamut::map::MapRuntimeResult startResult =
        ProcessClientSubPacket(runtime, *eventStart);

    const std::uint64_t expectedWeather =
        static_cast<std::uint64_t>(bahamut::protocol::map::kSetWeatherDalamudThunder) | (static_cast<std::uint64_t>(7) << 16);

    BAHAMUT_REQUIRE(beginFirstResult.Succeeded(), "Weather behavior should prime first session");
    BAHAMUT_REQUIRE(loginFirstResult.Succeeded(), "Weather behavior should zone in first session");
    BAHAMUT_REQUIRE(beginSecondResult.Succeeded(), "Weather behavior should prime second session");
    BAHAMUT_REQUIRE(loginSecondResult.Succeeded(), "Weather behavior should zone in second session");
    BAHAMUT_REQUIRE(startResult.Succeeded(), "Zone-wide weather should broadcast through Lua runtime action path");
    BAHAMUT_REQUIRE(CountWeatherPacketsForTarget(startResult.clientSends, 0x100, expectedWeather) == 1, "Zone-wide weather should target the source player");
    BAHAMUT_REQUIRE(CountWeatherPacketsForTarget(startResult.clientSends, 0x101, expectedWeather) == 1, "Zone-wide weather should target another player in the same zone");
    BAHAMUT_REQUIRE(!HasAnyItemChangeCall(characterInterface.db), "Zone-wide weather should not mutate inventory");
    BAHAMUT_REQUIRE(characterInterface.db.callsMatching(bahamut::map::kSaveCharacterScenarioQuestSql).empty(), "Zone-wide weather should not save quests");
}

} // namespace
