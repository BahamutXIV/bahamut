#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace bahamut::map
{

inline constexpr std::string_view kGmCommandPrefix = "!";

struct GmCommandArg
{
    enum class Kind
    {
        Nil,
        Integer,
        Number,
        String,
        // One complete selector-0x2E Completion control.
        FixedControl,
        // Any other control bytes in quoted-name arguments. Later arguments are Nil.
        UnsupportedControl,
    };

    Kind          kind         = Kind::Nil;
    std::int64_t  integerValue = 0;
    double        numberValue  = 0.0;
    std::string   stringValue;
    std::uint32_t category = 0;
    std::uint32_t key      = 0;
};

struct GmFixedControl
{
    std::uint32_t category = 0;
    std::uint32_t key      = 0;
    std::size_t   length   = 0; // bytes from the 02 start through the 03 terminator
};

struct GmCommandLine
{
    std::string name;         // lowercase command name without the GM prefix
    std::string argumentText; // everything after the command token, trimmed at both ends
    std::string rawLine;      // the full line verbatim including the GM prefix
};

// Requires the GM prefix followed by a nonempty command name.
[[nodiscard]] std::optional<GmCommandLine> SplitGmCommandLine(std::string_view line);

// Decodes `02 2E E(length) E(category) E(key) 03` at offset. E is 01..D7 for
// lead - 1, or F0..FE with mask lead - 0xEF and the selected nonzero bytes b3..b0.
// xivl-tools:docs/formats/fixed-control.md, Authenticated format (AT-COMP-007).
[[nodiscard]] std::optional<GmFixedControl> DecodeFixedControl(std::string_view text, std::size_t offset);

// Specifiers are i integer, d double, s token, q quoted-name token, r rest of
// the line, and b raw line. A lone s consumes the remainder. q opts into
// quote/arity validation, and there a token starting with 02 must be one
// complete control followed by whitespace or the end. Any other 02 byte yields
// UnsupportedControl.
// A leading r gives the whole remainder as one string, except that a leading
// quoted name or complete control stands alone and the text after it becomes
// the second argument. An 02 byte elsewhere yields UnsupportedControl, and any
// other control byte leaves every argument Nil.
// Other specifiers retain whitespace parsing and ignore extra tokens.
[[nodiscard]] std::vector<GmCommandArg> ParseGmCommandArgs(
    const GmCommandLine& line, std::string_view parameters);

// Replaces C0 controls, DEL and bytes outside well-formed UTF-8 with \xNN, so
// audit rows and logs never carry raw control sequences or invalid UTF-8.
[[nodiscard]] std::string EscapeGmControlBytes(std::string_view text);

// The refusal sentence for control arguments the command cannot take, or nullopt.
// Only an r specifier accepts a FixedControl. The text never echoes control bytes.
[[nodiscard]] std::optional<std::string> GmControlRefusal(
    std::string_view              parameters,
    std::span<const GmCommandArg> args);

} // namespace bahamut::map
