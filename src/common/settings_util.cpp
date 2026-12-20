#include "settings_util.h"

#include <charconv>
#include <system_error>

namespace bahamut::common
{

std::optional<std::uint16_t> ParseStrictPort(std::string_view text)
{
    unsigned int                 parsed      = 0;
    const char*                  first       = text.data();
    const char*                  last        = text.data() + text.size();
    const std::from_chars_result parseResult = std::from_chars(first, last, parsed);

    if (parseResult.ec != std::errc() || parseResult.ptr != last || parsed < 1 || parsed > 65535)
    {
        return std::nullopt;
    }

    return static_cast<std::uint16_t>(parsed);
}

std::optional<std::uint32_t> ParseStrictUint32(std::string_view text)
{
    std::uint32_t                parsed      = 0;
    const char*                  first       = text.data();
    const char*                  last        = text.data() + text.size();
    const std::from_chars_result parseResult = std::from_chars(first, last, parsed);

    if (parseResult.ec != std::errc() || parseResult.ptr != last)
    {
        return std::nullopt;
    }

    return parsed;
}

} // namespace bahamut::common
