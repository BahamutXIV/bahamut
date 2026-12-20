#include "actor_name.h"

#include <cctype>

namespace bahamut::map
{
namespace
{

[[nodiscard]] std::string replaceAll(
    std::string      value,
    std::string_view search,
    std::string_view replacement)
{
    std::size_t offset = 0;
    while ((offset = value.find(search, offset)) != std::string::npos)
    {
        value.replace(offset, search.size(), replacement);
        offset += replacement.size();
    }

    return value;
}

void lowercaseFirst(std::string& value)
{
    if (value.empty())
    {
        return;
    }

    value[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(value[0])));
}

} // namespace

std::string AbbreviateActorClassName(std::string_view className)
{
    std::string value(className);
    value = replaceAll(value, "Populace", "Ppl");
    value = replaceAll(value, "Monster", "Mon");
    value = replaceAll(value, "Crowd", "Crd");
    value = replaceAll(value, "MapObj", "Map");
    value = replaceAll(value, "Object", "Obj");
    value = replaceAll(value, "Retainer", "Rtn");
    value = replaceAll(value, "Standard", "Std");
    lowercaseFirst(value);
    return value;
}

std::string AbbreviateActorZoneName(
    std::string_view zoneName,
    bool             isPrivateArea)
{
    std::string value(zoneName);
    value = replaceAll(value, "Field", "Fld");
    value = replaceAll(value, "Dungeon", "Dgn");
    value = replaceAll(value, "Town", "Twn");
    value = replaceAll(value, "Battle", "Btl");
    value = replaceAll(value, "Test", "Tes");
    value = replaceAll(value, "Event", "Evt");
    value = replaceAll(value, "Ship", "Shp");
    value = replaceAll(value, "Office", "Ofc");
    if (isPrivateArea && !value.empty())
    {
        value.back() = 'P';
    }

    lowercaseFirst(value);
    return value;
}

} // namespace bahamut::map
