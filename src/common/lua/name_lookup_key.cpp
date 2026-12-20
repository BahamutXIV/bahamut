#include "lua/name_lookup_key.h"

namespace bahamut::lua
{
namespace
{

[[nodiscard]] bool IsNameSeparator(char character)
{
    return character == ' ' || character == '_' || character == '\t' || character == '\n' ||
           character == '\r' || character == '\f' || character == '\v';
}

} // namespace

std::string NameLookupKey(std::string_view name)
{
    std::string key;
    key.reserve(name.size());
    bool pendingSeparator = false;
    for (const char character : name)
    {
        if (character == '\'')
        {
            continue;
        }

        if (IsNameSeparator(character))
        {
            pendingSeparator = !key.empty();
            continue;
        }

        if (pendingSeparator)
        {
            key.push_back('_');
            pendingSeparator = false;
        }
        key.push_back(character >= 'a' && character <= 'z' ? static_cast<char>(character - 'a' + 'A') : character);
    }

    return key;
}

} // namespace bahamut::lua
