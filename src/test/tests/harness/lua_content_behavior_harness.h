#pragma once

#include "event_packet_harness.h"
#include "lua/lua_host_runtime.h"
#include "map_runtime.h"
#include "protocol/sub_packet.h"
#include "zone/zone_registry.h"

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::tests::harness
{

[[nodiscard]] bool NearlyEqual(double left, double right);

[[nodiscard]] std::filesystem::path ProjectScriptsRoot();
[[nodiscard]] std::filesystem::path WeatherScriptsRoot();

[[nodiscard]] bahamut::map::MapSession   MakePlayerSession();
[[nodiscard]] bahamut::map::ZoneRegistry MakeZoneRegistry(
    std::uint32_t    zoneId    = 23001,
    std::string_view zoneName  = "sea0Field01",
    std::uint32_t    regionId  = 101,
    std::string_view classPath = "/Area/Zone/ZoneMasterSeaS0");

[[nodiscard]] std::vector<bahamut::map::MapLuaStaticActorEntry> BuildCommandActors(
    std::uint32_t    actorId,
    std::string_view actorName);

[[nodiscard]] std::vector<std::uint8_t> LuaNumberTail(
    std::initializer_list<std::int32_t> values);
[[nodiscard]] std::vector<std::uint8_t> EmoteStandardCommandTail(
    std::int32_t                 emoteId,
    std::int32_t                 showText,
    std::optional<std::uint32_t> targetId);
[[nodiscard]] std::vector<std::uint8_t> ChocoboRideCommandTail(bool isGoobbue);
[[nodiscard]] std::vector<std::uint8_t> WeatherCommandTail(
    std::uint16_t weatherId,
    std::uint16_t transitionTime,
    bool          zoneWide);

} // namespace bahamut::tests::harness
