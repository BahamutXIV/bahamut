#include "gm_command_parser.h"

#include <algorithm>
#include <cctype>
#include <charconv>

namespace bahamut::map
{
namespace
{

constexpr char kControlStart = '\x02';

[[nodiscard]] bool isSpace(char character)
{
    return std::isspace(static_cast<unsigned char>(character)) != 0;
}

[[nodiscard]] std::vector<std::string_view> tokenizeWhitespace(std::string_view text)
{
    std::vector<std::string_view> tokens;

    std::size_t index = 0;
    while (index < text.size())
    {
        while (index < text.size() && isSpace(text[index]))
        {
            ++index;
        }
        if (index >= text.size())
        {
            break;
        }

        const std::size_t start = index;
        while (index < text.size() && !isSpace(text[index]))
        {
            ++index;
        }
        tokens.push_back(text.substr(start, index - start));
    }

    return tokens;
}

struct FixedNumber
{
    std::uint32_t value = 0;
    std::size_t   size  = 0;
};

// Reads one E-encoded number inside [offset, limit).
[[nodiscard]] std::optional<FixedNumber> readFixedNumber(std::string_view text, std::size_t offset, std::size_t limit)
{
    if (offset >= limit)
    {
        return std::nullopt;
    }
    const auto lead = static_cast<unsigned char>(text[offset]);
    if (lead >= 0x01U && lead <= 0xD7U)
    {
        return FixedNumber{ static_cast<std::uint32_t>(lead - 1U), 1 };
    }
    if (lead < 0xF0U || lead > 0xFEU)
    {
        return std::nullopt;
    }

    const unsigned mask     = lead - 0xEFU;
    std::uint32_t  value    = 0;
    std::size_t    position = offset + 1;
    for (int bit = 3; bit >= 0; --bit)
    {
        if ((mask & (1U << bit)) == 0U)
        {
            continue;
        }
        if (position >= limit)
        {
            return std::nullopt;
        }
        const auto byte = static_cast<unsigned char>(text[position++]);
        if (byte == 0U)
        {
            return std::nullopt;
        }
        value |= static_cast<std::uint32_t>(byte) << (8 * bit);
    }
    return FixedNumber{ value, position - offset };
}

struct QuotedToken
{
    enum class Kind
    {
        Text,
        Control,
        Unsupported,
    };

    Kind             kind = Kind::Text;
    std::string_view text;
    GmFixedControl   control;
};

// Opt-in quoted names leave the existing i/d/s/b token rules unchanged.
// A control payload may contain whitespace or quote bytes, so it is consumed
// by its declared length. Tokenizing stops at the first unsupported control.
[[nodiscard]] std::optional<std::vector<QuotedToken>> tokenizeQuotedArguments(std::string_view text)
{
    std::vector<QuotedToken> tokens;
    std::size_t              index = 0;
    while (index < text.size())
    {
        while (index < text.size() && isSpace(text[index]))
        {
            ++index;
        }
        if (index == text.size())
        {
            break;
        }
        if (text[index] == kControlStart)
        {
            const std::optional<GmFixedControl> control = DecodeFixedControl(text, index);
            if (control.has_value() &&
                (index + control->length == text.size() || isSpace(text[index + control->length])))
            {
                tokens.push_back({ QuotedToken::Kind::Control, text.substr(index, control->length), *control });
                index += control->length;
                continue;
            }
            tokens.push_back({ QuotedToken::Kind::Unsupported, text.substr(index), {} });
            return tokens;
        }
        const bool        quoted = text[index] == '"';
        const std::size_t start  = quoted ? ++index : index;
        while (index < text.size() && (quoted ? text[index] != '"' : !isSpace(text[index])))
        {
            if (text[index] == kControlStart)
            {
                tokens.push_back({ QuotedToken::Kind::Unsupported, text.substr(start), {} });
                return tokens;
            }
            const auto value = static_cast<unsigned char>(text[index]);
            if (value < 32U || value == 127U || (!quoted && text[index] == '"'))
            {
                return std::nullopt;
            }
            ++index;
        }
        if (quoted && (index == text.size() || index == start))
        {
            return std::nullopt;
        }
        tokens.push_back({ QuotedToken::Kind::Text, text.substr(start, index - start), {} });
        if (quoted)
        {
            ++index;
            if (index < text.size() && !isSpace(text[index]))
            {
                if (text[index] == kControlStart)
                {
                    tokens.back() = { QuotedToken::Kind::Unsupported, text.substr(start), {} };
                    return tokens;
                }
                return std::nullopt;
            }
        }
    }
    return tokens;
}

[[nodiscard]] GmCommandArg parseIntegerArg(std::string_view token)
{
    GmCommandArg arg;

    std::int64_t value   = 0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
    if (ec == std::errc{} && ptr == token.data() + token.size())
    {
        arg.kind         = GmCommandArg::Kind::Integer;
        arg.integerValue = value;
    }

    return arg;
}

[[nodiscard]] GmCommandArg parseNumberArg(std::string_view token)
{
    GmCommandArg arg;

    double value         = 0.0;
    const auto [ptr, ec] = std::from_chars(token.data(), token.data() + token.size(), value);
    if (ec == std::errc{} && ptr == token.data() + token.size())
    {
        arg.kind        = GmCommandArg::Kind::Number;
        arg.numberValue = value;
    }

    return arg;
}

[[nodiscard]] GmCommandArg stringArg(std::string_view token)
{
    GmCommandArg arg;
    arg.kind        = GmCommandArg::Kind::String;
    arg.stringValue = std::string(token);
    return arg;
}

[[nodiscard]] GmCommandArg controlArg(const GmFixedControl& control)
{
    GmCommandArg arg;
    arg.kind     = GmCommandArg::Kind::FixedControl;
    arg.category = control.category;
    arg.key      = control.key;
    return arg;
}

[[nodiscard]] GmCommandArg unsupportedControlArg()
{
    GmCommandArg arg;
    arg.kind = GmCommandArg::Kind::UnsupportedControl;
    return arg;
}

[[nodiscard]] std::vector<GmCommandArg> parseQuotedArgs(const GmCommandLine& line, std::string_view parameters)
{
    const auto parsed = tokenizeQuotedArguments(line.argumentText);
    if (!parsed.has_value())
    {
        std::vector<GmCommandArg> rejected(parameters.size());
        if (!rejected.empty() && line.argumentText.find(kControlStart) != std::string::npos)
        {
            rejected.front() = unsupportedControlArg();
        }
        return rejected;
    }
    const auto& tokens = *parsed;
    if (tokens.size() > parameters.size())
    {
        // A control beyond the declared arguments is still refused explicitly.
        std::vector<GmCommandArg> rejected(parameters.size());
        const bool                hasControl = std::any_of(tokens.begin(), tokens.end(), [](const QuotedToken& token)
                                                           {
                                                return token.kind != QuotedToken::Kind::Text;
                                                           });
        if (hasControl && !rejected.empty())
        {
            rejected.back() = unsupportedControlArg();
        }
        return rejected;
    }

    std::vector<GmCommandArg> results;
    results.reserve(parameters.size());

    std::size_t tokenIndex = 0;
    for (const char specifier : parameters)
    {
        if (specifier == 'b')
        {
            results.push_back(stringArg(line.rawLine));
            continue;
        }
        if (tokenIndex >= tokens.size())
        {
            results.emplace_back();
            continue;
        }

        const QuotedToken& token = tokens[tokenIndex];
        ++tokenIndex;
        if (token.kind == QuotedToken::Kind::Unsupported)
        {
            results.push_back(unsupportedControlArg());
            results.resize(parameters.size());
            break;
        }
        if (token.kind == QuotedToken::Kind::Control)
        {
            results.push_back(controlArg(token.control));
            continue;
        }

        switch (specifier)
        {
            case 'i':
                results.push_back(parseIntegerArg(token.text));
                break;
            case 'd':
                results.push_back(parseNumberArg(token.text));
                break;
            case 'q':
            case 's':
                results.push_back(stringArg(token.text));
                break;
            default:
                results.emplace_back();
                break;
        }
    }

    return results;
}

// The line is one string. A leading complete control or quoted name stands alone,
// and the text after it becomes the second argument.
[[nodiscard]] std::vector<GmCommandArg> parseRestArgs(const GmCommandLine& line, std::string_view parameters)
{
    std::vector<GmCommandArg> results(parameters.size());
    std::string_view          text = line.argumentText;
    if (text.empty())
    {
        return results;
    }

    std::string_view              name = text;
    std::string_view              tail;
    std::optional<GmFixedControl> control;
    if (text.front() == kControlStart)
    {
        control = DecodeFixedControl(text, 0);
        if (!control.has_value() || (control->length != text.size() && !isSpace(text[control->length])))
        {
            results.front() = unsupportedControlArg();
            return results;
        }
        name = {};
        tail = text.substr(control->length);
    }
    else if (text.front() == '"')
    {
        const std::size_t close = text.find('"', 1);
        if (close != std::string_view::npos && close > 1 &&
            (close + 1 == text.size() || isSpace(text[close + 1])))
        {
            name = text.substr(1, close - 1);
            tail = text.substr(close + 1);
        }
    }

    for (const std::string_view part : { name, tail })
    {
        for (const char character : part)
        {
            const auto value = static_cast<unsigned char>(character);
            if (character == kControlStart)
            {
                results.front() = unsupportedControlArg();
                return results;
            }
            if (value < 32U || value == 127U)
            {
                return results;
            }
        }
    }

    results.front() = control.has_value() ? controlArg(*control) : stringArg(name);
    while (!tail.empty() && isSpace(tail.front()))
    {
        tail.remove_prefix(1);
    }
    if (!tail.empty() && results.size() > 1)
    {
        results[1] = stringArg(tail);
    }
    return results;
}

} // namespace

std::optional<GmCommandLine> SplitGmCommandLine(std::string_view line)
{
    if (!line.starts_with(kGmCommandPrefix))
    {
        return std::nullopt;
    }

    const std::string raw(line);

    std::size_t       index     = kGmCommandPrefix.size();
    const std::size_t nameStart = index;
    while (index < line.size() && !isSpace(line[index]))
    {
        ++index;
    }
    std::string name(line.substr(nameStart, index - nameStart));
    if (name.empty())
    {
        return std::nullopt;
    }
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char character)
                   {
                       return static_cast<char>(std::tolower(character));
                   });

    while (index < line.size() && isSpace(line[index]))
    {
        ++index;
    }

    std::size_t argumentEnd = line.size();
    while (argumentEnd > index && isSpace(line[argumentEnd - 1]))
    {
        --argumentEnd;
    }

    GmCommandLine result;
    result.name         = std::move(name);
    result.argumentText = std::string(line.substr(index, argumentEnd - index));
    result.rawLine      = raw;
    return result;
}

std::optional<GmFixedControl> DecodeFixedControl(std::string_view text, std::size_t offset)
{
    if (offset >= text.size() || text.size() - offset < 2 || text[offset] != kControlStart ||
        text[offset + 1] != '\x2E')
    {
        return std::nullopt;
    }

    const std::optional<FixedNumber> length = readFixedNumber(text, offset + 2, text.size());
    if (!length.has_value())
    {
        return std::nullopt;
    }
    const std::size_t payloadStart = offset + 2 + length->size;
    // The terminator must follow the declared payload inside the text.
    if (length->value >= text.size() - payloadStart)
    {
        return std::nullopt;
    }
    const std::size_t payloadEnd = payloadStart + length->value;

    const std::optional<FixedNumber> category = readFixedNumber(text, payloadStart, payloadEnd);
    if (!category.has_value())
    {
        return std::nullopt;
    }
    const std::optional<FixedNumber> key = readFixedNumber(text, payloadStart + category->size, payloadEnd);
    if (!key.has_value() || payloadStart + category->size + key->size != payloadEnd ||
        text[payloadEnd] != '\x03')
    {
        return std::nullopt;
    }

    return GmFixedControl{ category->value, key->value, payloadEnd + 1 - offset };
}

std::vector<GmCommandArg> ParseGmCommandArgs(const GmCommandLine& line, std::string_view parameters)
{
    if (parameters.size() == 1 && parameters.front() == 's')
    {
        if (line.argumentText.empty())
        {
            return { GmCommandArg{} };
        }
        return { stringArg(line.argumentText) };
    }

    if (!parameters.empty() && parameters.front() == 'r')
    {
        return parseRestArgs(line, parameters);
    }

    if (parameters.find('q') != std::string_view::npos)
    {
        return parseQuotedArgs(line, parameters);
    }

    const std::vector<std::string_view> tokens = tokenizeWhitespace(line.argumentText);

    std::vector<GmCommandArg> results;
    results.reserve(parameters.size());

    std::size_t tokenIndex = 0;
    for (const char specifier : parameters)
    {
        if (specifier == 'b')
        {
            results.push_back(stringArg(line.rawLine));
            continue;
        }

        if (tokenIndex >= tokens.size())
        {
            results.emplace_back();
            continue;
        }

        const std::string_view token = tokens[tokenIndex];
        ++tokenIndex;

        switch (specifier)
        {
            case 'i':
                results.push_back(parseIntegerArg(token));
                break;
            case 'd':
                results.push_back(parseNumberArg(token));
                break;
            case 's':
                results.push_back(stringArg(token));
                break;
            default:
                results.emplace_back();
                break;
        }
    }

    return results;
}

std::string EscapeGmControlBytes(std::string_view text)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string           escaped;
    escaped.reserve(text.size());
    const auto escapeByte = [&](unsigned char byte)
    {
        escaped += "\\x";
        escaped += kHex[byte >> 4U];
        escaped += kHex[byte & 0x0FU];
    };
    for (std::size_t index = 0; index < text.size();)
    {
        const auto lead = static_cast<unsigned char>(text[index]);
        if (lead < 0x20U || lead == 0x7FU)
        {
            escapeByte(lead);
            ++index;
            continue;
        }
        if (lead < 0x80U)
        {
            escaped += static_cast<char>(lead);
            ++index;
            continue;
        }
        // Well-formed UTF-8 lead ranges and their first-continuation bounds.
        std::size_t   length = 0;
        unsigned char low    = 0x80U;
        unsigned char high   = 0xBFU;
        if (lead >= 0xC2U && lead <= 0xDFU)
        {
            length = 2;
        }
        else if (lead >= 0xE0U && lead <= 0xEFU)
        {
            length = 3;
            low    = lead == 0xE0U ? 0xA0U : 0x80U;
            high   = lead == 0xEDU ? 0x9FU : 0xBFU;
        }
        else if (lead >= 0xF0U && lead <= 0xF4U)
        {
            length = 4;
            low    = lead == 0xF0U ? 0x90U : 0x80U;
            high   = lead == 0xF4U ? 0x8FU : 0xBFU;
        }
        bool valid = length != 0 && index + length <= text.size();
        for (std::size_t offset = 1; valid && offset < length; ++offset)
        {
            const auto next = static_cast<unsigned char>(text[index + offset]);
            valid           = offset == 1 ? next >= low && next <= high : next >= 0x80U && next <= 0xBFU;
        }
        if (!valid)
        {
            escapeByte(lead);
            ++index;
            continue;
        }
        escaped.append(text.substr(index, length));
        index += length;
    }
    return escaped;
}

std::optional<std::string> GmControlRefusal(std::string_view parameters, std::span<const GmCommandArg> args)
{
    bool misplacedSelection = false;
    for (std::size_t index = 0; index < args.size(); ++index)
    {
        if (args[index].kind == GmCommandArg::Kind::UnsupportedControl)
        {
            return "Unsupported auto-translate control.";
        }
        if (args[index].kind == GmCommandArg::Kind::FixedControl &&
            (index >= parameters.size() || parameters[index] != 'r'))
        {
            misplacedSelection = true;
        }
    }
    if (misplacedSelection)
    {
        return "This command does not accept auto-translate selections; type a name or ID.";
    }
    return std::nullopt;
}

} // namespace bahamut::map
