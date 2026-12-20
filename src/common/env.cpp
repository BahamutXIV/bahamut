#include "env.h"

#include <cstdlib>
#include <string>

namespace bahamut::common
{

std::optional<std::string> GetEnv(std::string_view name)
{
    const std::string nameText(name);
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
    const char* value = std::getenv(nameText.c_str());
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
    if (value == nullptr)
    {
        return std::nullopt;
    }
    return std::string(value);
}

std::string ResolveBindHost(std::string_view defaultAddress)
{
    if (std::optional<std::string> host = GetEnv("BAHAMUT_BIND_HOST");
        host.has_value() && !host->empty())
    {
        return *host;
    }
    return std::string(defaultAddress);
}

} // namespace bahamut::common
