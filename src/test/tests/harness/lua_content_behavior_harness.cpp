#include "lua_content_behavior_harness.h"

#include "actor/static_actors.h"

#include <iostream>
#include <utility>

namespace bahamut::tests::harness
{
namespace
{

void AppendLuaNumber(std::vector<std::uint8_t>& bytes, std::int32_t value)
{
    bytes.push_back(0x00);
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void AppendLuaUInt32(std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    bytes.push_back(0x00);
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void AppendLuaNil(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(0x05);
}

void AppendLuaBoolean(std::vector<std::uint8_t>& bytes, bool value)
{
    bytes.push_back(value ? 0x03 : 0x04);
}

void AppendLuaEnd(std::vector<std::uint8_t>& bytes)
{
    bytes.push_back(0x0F);
}

} // namespace

bool NearlyEqual(double left, double right)
{
    const double diff = left > right ? left - right : right - left;
    return diff < 0.00001;
}

std::filesystem::path ProjectScriptsRoot()
{
    return std::filesystem::current_path() / "scripts";
}

std::filesystem::path WeatherScriptsRoot()
{
    return std::filesystem::current_path() / "src" / "test" / "tests" / "fixtures" / "lua" / "map_runtime_weather";
}

bahamut::map::MapSession MakePlayerSession()
{
    bahamut::map::MapSession session;
    session.sessionId = 0x100;
    session.zoneId    = 23001;

    bahamut::map::CharacterCore character;
    character.id                   = 0x100;
    character.name                 = "Aldric";
    character.currentZoneId        = 23001;
    character.initialTown          = 2;
    character.playTime             = 900;
    character.tribe                = 2;
    character.parameters.mainSkill = bahamut::ClassId::Gla;
    character.statusEffects.push_back({ 223129, 30, 42, 3000, 2, 7 });
    character.statusEffects.push_back({ 223140, 45, 84, 1500, 1, 3 });
    character.scenarioQuests.push_back({ 2, 110001, "{}", 0, 0 });
    session.character = std::move(character);
    return session;
}

bahamut::map::ZoneRegistry MakeZoneRegistry(
    std::uint32_t    zoneId,
    std::string_view zoneName,
    std::uint32_t    regionId,
    std::string_view classPath)
{
    bahamut::map::ZoneDefinition zone;
    zone.id        = zoneId;
    zone.zoneName  = zoneName;
    zone.regionId  = static_cast<std::uint16_t>(regionId);
    zone.classPath = classPath;

    bahamut::map::ZoneRegistry registry;
    (void)registry.AddZone(std::move(zone));
    return registry;
}

std::vector<bahamut::map::MapLuaStaticActorEntry> BuildCommandActors(
    std::uint32_t    actorId,
    std::string_view actorName)
{
    const std::vector<bahamut::map::StaticActorEntry> entries = {
        { actorId, std::string(actorName), bahamut::map::StaticActorKind::Command }
    };
    bahamut::map::StaticActorsBuildResult build =
        bahamut::map::BuildStaticActors(entries);
    if (!build.Succeeded())
    {
        return {};
    }

    return bahamut::map::BuildMapLuaStaticActorEntries(build.actors);
}

std::vector<std::uint8_t> LuaNumberTail(
    std::initializer_list<std::int32_t> values)
{
    std::vector<std::uint8_t> bytes;
    for (std::int32_t value : values)
    {
        AppendLuaNumber(bytes, value);
    }

    AppendLuaEnd(bytes);
    return bytes;
}

std::vector<std::uint8_t> EmoteStandardCommandTail(
    std::int32_t                 emoteId,
    std::int32_t                 showText,
    std::optional<std::uint32_t> targetId)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaNumber(bytes, emoteId);
    AppendLuaNumber(bytes, showText);
    AppendLuaNil(bytes);
    AppendLuaNil(bytes);
    if (targetId.has_value())
    {
        AppendLuaUInt32(bytes, *targetId);
    }
    else
    {
        AppendLuaNil(bytes);
    }

    AppendLuaEnd(bytes);
    return bytes;
}

std::vector<std::uint8_t> ChocoboRideCommandTail(bool isGoobbue)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaBoolean(bytes, isGoobbue);
    AppendLuaEnd(bytes);
    return bytes;
}

std::vector<std::uint8_t> WeatherCommandTail(
    std::uint16_t weatherId,
    std::uint16_t transitionTime,
    bool          zoneWide)
{
    std::vector<std::uint8_t> bytes;
    AppendLuaNumber(bytes, weatherId);
    AppendLuaNumber(bytes, transitionTime);
    AppendLuaBoolean(bytes, zoneWide);
    AppendLuaEnd(bytes);
    return bytes;
}

} // namespace bahamut::tests::harness
