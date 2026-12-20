#include <catch2/catch_test_macros.hpp>

#include "gm_command_parser.h"
#include "harness/require.h"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace
{

TEST_CASE("GM command split produces the name argument text and raw line", "[map][gm-command-parser]")
{
    const auto parsed = bahamut::map::SplitGmCommandLine(
        std::string(bahamut::map::kGmCommandPrefix) + "setpos 10 20 30");

    BAHAMUT_REQUIRE(parsed.has_value(), "a well-formed line should split");
    BAHAMUT_REQUIRE(parsed->name == "setpos", "name should be lowercased without the GM prefix");
    BAHAMUT_REQUIRE(parsed->argumentText == "10 20 30", "argumentText should be the front-trimmed remainder");
    BAHAMUT_REQUIRE(parsed->rawLine == std::string(bahamut::map::kGmCommandPrefix) + "setpos 10 20 30", "rawLine should be the full line verbatim");
}

TEST_CASE("GM command prefix is nonempty", "[map][gm-command-parser]")
{
    BAHAMUT_REQUIRE(!bahamut::map::kGmCommandPrefix.empty(), "the GM command prefix should be nonempty");
}

TEST_CASE("GM command split lowercases the name", "[map][gm-command-parser]")
{
    const auto parsed = bahamut::map::SplitGmCommandLine("!SetPos 1 2 3");

    BAHAMUT_REQUIRE(parsed.has_value(), "a mixed-case name should still split");
    BAHAMUT_REQUIRE(parsed->name == "setpos", "name should be lowercased");
}

TEST_CASE("GM command split rejects a line without the bang prefix", "[map][gm-command-parser]")
{
    const auto parsed = bahamut::map::SplitGmCommandLine("setpos 1 2 3");
    BAHAMUT_REQUIRE(!parsed.has_value(), "a line without a leading '!' should not split");
}

TEST_CASE("GM command split rejects an empty command name", "[map][gm-command-parser]")
{
    const auto parsed = bahamut::map::SplitGmCommandLine("!   trailing");
    BAHAMUT_REQUIRE(!parsed.has_value(), "a line with no command token after '!' should not split");
}

TEST_CASE("GM command split yields empty argument text for a bare command", "[map][gm-command-parser]")
{
    const auto parsed = bahamut::map::SplitGmCommandLine("!info");

    BAHAMUT_REQUIRE(parsed.has_value(), "a bare command should still split");
    BAHAMUT_REQUIRE(parsed->name == "info", "name should be read");
    BAHAMUT_REQUIRE(parsed->argumentText.empty(), "argumentText should be empty when there are no arguments");
}

TEST_CASE("GM argument parsing reads an integer specifier", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!give 42");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "i");

    BAHAMUT_REQUIRE(args.size() == 1, "one specifier should yield one arg");
    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::Integer, "i should parse to Integer");
    BAHAMUT_REQUIRE(args[0].integerValue == 42, "the integer value should round-trip");
}

TEST_CASE("GM argument parsing reads a negative integer", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!give -7");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "i");

    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::Integer, "negative tokens should parse");
    BAHAMUT_REQUIRE(args[0].integerValue == -7, "the negative integer value should round-trip");
}

TEST_CASE("GM argument parsing returns nil for an invalid integer", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!give abc");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "i");

    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::Nil, "an unparseable integer token should be Nil");
}

TEST_CASE("GM argument parsing reads a number specifier", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!speed 1.5");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "d");

    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::Number, "d should parse to Number");
    BAHAMUT_REQUIRE(args[0].numberValue == 1.5, "the double value should round-trip");
}

TEST_CASE("GM argument parsing returns nil for an invalid number", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!speed nope");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "d");

    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::Nil, "an unparseable double token should be Nil");
}

TEST_CASE("GM lone s specifier takes the whole argument text as one string", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!announce hello world");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "s");

    // A lone s consumes the remaining argument text without tokenizing it.
    BAHAMUT_REQUIRE(args.size() == 1, "lone s should yield one arg");
    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::String, "lone s should parse to String");
    BAHAMUT_REQUIRE(args[0].stringValue == "hello world", "lone s should capture the whole argumentText verbatim");
}

TEST_CASE("GM lone s specifier preserves internal spacing unsplit", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!say hello world  spaced");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "s");

    BAHAMUT_REQUIRE(args.size() == 1, "lone s should still yield one arg");
    BAHAMUT_REQUIRE(args[0].stringValue == "hello world  spaced", "lone s should preserve internal spacing verbatim, unsplit");
}

TEST_CASE("GM repeated s specifiers take one token each", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!mail alice bob");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "ss");

    BAHAMUT_REQUIRE(args.size() == 2, "two s specifiers should yield two args");
    BAHAMUT_REQUIRE(args[0].stringValue == "alice", "the first s should take the first token");
    BAHAMUT_REQUIRE(args[1].stringValue == "bob", "the second s should take the second token");
}

TEST_CASE("GM b specifier returns the full raw line", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!kick somePlayer reason text");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "b");

    BAHAMUT_REQUIRE(args.size() == 1, "b should yield one arg");
    BAHAMUT_REQUIRE(args[0].stringValue == "!kick somePlayer reason text", "b should return the raw line verbatim including the command name");
    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::String, "b should carry its value as String");
}

TEST_CASE("GM b specifier consumes no tokens", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!kick 5 somePlayer");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "bi");

    BAHAMUT_REQUIRE(args.size() == 2, "b followed by i should yield two args");
    BAHAMUT_REQUIRE(args[0].stringValue == "!kick 5 somePlayer", "b should still be the full raw line");
    BAHAMUT_REQUIRE(args[1].kind == bahamut::map::GmCommandArg::Kind::Integer, "i after b should read the first token");
    BAHAMUT_REQUIRE(args[1].integerValue == 5, "i after b should not be shifted by b consuming a token");
}

TEST_CASE("GM missing trailing argument parses as nil", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!zone 10 20");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "iis");

    BAHAMUT_REQUIRE(args.size() == 3, "iis should yield three args");
    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::Integer, "the first i should parse");
    BAHAMUT_REQUIRE(args[0].integerValue == 10, "the first i value should round-trip");
    BAHAMUT_REQUIRE(args[1].kind == bahamut::map::GmCommandArg::Kind::Integer, "the second i should parse");
    BAHAMUT_REQUIRE(args[1].integerValue == 20, "the second i value should round-trip");
    BAHAMUT_REQUIRE(args[2].kind == bahamut::map::GmCommandArg::Kind::Nil, "the missing trailing s should be Nil");
}

TEST_CASE("GM extra argument tokens are ignored", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!give 1 2 3 4");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "i");

    BAHAMUT_REQUIRE(args.size() == 1, "one specifier should still yield one arg with extra tokens present");
    BAHAMUT_REQUIRE(args[0].integerValue == 1, "only the first token should be consumed");
}

TEST_CASE("GM lone s specifier with no arguments is nil", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!announce");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "s");

    BAHAMUT_REQUIRE(args.size() == 1, "lone s with no arguments should still yield one arg");
    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::Nil, "lone s with an empty argumentText should be Nil, not an empty string");
}

TEST_CASE("GM lone s specifier trims trailing padding", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!goto Limsatwo Test   ");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "s");

    BAHAMUT_REQUIRE(args.size() == 1, "lone s should still yield one arg");
    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::String, "lone s should parse to String");
    BAHAMUT_REQUIRE(args[0].stringValue == "Limsatwo Test", "lone s should drop trailing padding so exact-name lookups match");
}

TEST_CASE("GM empty parameters specifier yields no arguments", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!info extra tokens");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "");

    BAHAMUT_REQUIRE(args.empty(), "an empty parameters specifier should yield an empty args vector");
}

TEST_CASE("GM unknown specifier is nil and consumes one token", "[map][gm-command-parser]")
{
    const auto line = bahamut::map::SplitGmCommandLine("!give 99 5");
    const auto args = bahamut::map::ParseGmCommandArgs(*line, "xi");

    BAHAMUT_REQUIRE(args.size() == 2, "an unknown specifier followed by i should yield two args");
    BAHAMUT_REQUIRE(args[0].kind == bahamut::map::GmCommandArg::Kind::Nil, "an unknown specifier should be Nil");
    BAHAMUT_REQUIRE(args[1].kind == bahamut::map::GmCommandArg::Kind::Integer, "i after an unknown specifier should parse");
    BAHAMUT_REQUIRE(args[1].integerValue == 5, "i after an unknown specifier should read the second token");
}

} // namespace

TEST_CASE("GM named arguments preserve exact quoted names and optional values", "[map][gm][gm-command-parser]")
{
    using namespace bahamut::map;
    const auto line = SplitGmCommandLine("!additem \"Dated Bronze Dagger\" 2 0");
    REQUIRE(line.has_value());
    const auto args = ParseGmCommandArgs(*line, "qss");
    REQUIRE(args.size() == 3);
    CHECK(args[0].stringValue == "Dated Bronze Dagger");
    CHECK(args[1].stringValue == "2");
    CHECK(args[2].stringValue == "0");
    const auto omitted = ParseGmCommandArgs(*SplitGmCommandLine("!additem Bronze_Dagger"), "qss");
    CHECK(omitted[1].kind == GmCommandArg::Kind::Nil);
    const auto invalid = ParseGmCommandArgs(*SplitGmCommandLine("!additem Bronze_Dagger bad"), "qss");
    CHECK(invalid[1].stringValue == "bad");
    for (const auto text : { "!zone \"Limsa Lominsa", "!zone \"Limsa Lominsa\"tail", "!additem 1 2 0 extra" })
    {
        const auto rejected = ParseGmCommandArgs(*SplitGmCommandLine(text), "qss");
        CHECK(rejected[0].kind == GmCommandArg::Kind::Nil);
    }
}

TEST_CASE("GM typed names refuse opaque Completion controls", "[map][gm][gm-command-parser]")
{
    using namespace bahamut::map;
    const std::string control = "\x02\x2E\x04\x02\xF0\xCF\x03";
    for (const std::string& command : { std::string("!zone "), std::string("!additem ") })
    {
        const auto line = SplitGmCommandLine(command + control);
        REQUIRE(line.has_value());
        CHECK(line->rawLine == command + control);
        const std::string_view parameters = command == "!zone " ? "qsss" : "qss";
        const auto             arguments  = ParseGmCommandArgs(*line, parameters);
        REQUIRE(arguments[0].kind == GmCommandArg::Kind::FixedControl);
        CHECK(arguments[0].category == 1U);
        CHECK(arguments[0].key == 207U);
        const auto refusal = GmControlRefusal(parameters, arguments);
        REQUIRE(refusal.has_value());
        CHECK(*refusal == "This command does not accept auto-translate selections; type a name or ID.");
        CHECK(refusal->find('\x02') == std::string::npos);
    }

    // A lone s still carries the control bytes unchanged.
    const auto announce = SplitGmCommandLine("!announce " + control);
    REQUIRE(announce.has_value());
    const auto raw = ParseGmCommandArgs(*announce, "s");
    REQUIRE(raw.size() == 1);
    CHECK(raw[0].kind == GmCommandArg::Kind::String);
    CHECK(raw[0].stringValue == control);
    CHECK_FALSE(GmControlRefusal("s", raw).has_value());
}

TEST_CASE("GM fixed controls decode the authenticated number encoding", "[map][gm][gm-command-parser]")
{
    using namespace bahamut::map;

    struct Example
    {
        std::string   bytes;
        std::uint32_t category;
        std::uint32_t key;
    };

    // xivl-tools:docs/formats/fixed-control.md, Authenticated format and
    // Conditional initial registry lookup.
    const Example examples[] = {
        { std::string("\x02\x2E\x05\x15\xF2\x04\x1B\x03", 8), 20U, 1051U },
        { std::string("\x02\x2E\x05\x15\xF2\x04\x4D\x03", 8), 20U, 1101U },
        { std::string("\x02\x2E\x05\x15\xF2\x03\xE9\x03", 8), 20U, 1001U },
        { std::string("\x02\x2E\x05\x09\xF2\x03\xCE\x03", 8), 8U, 974U },
        { std::string("\x02\x2E\x06\x17\xF6\x0F\x42\x42\x03", 9), 22U, 1000002U },
        { std::string("\x02\x2E\x04\x02\xF0\xCF\x03", 7), 1U, 207U },
        { std::string("\x02\x2E\x04\x02\xF1\x01\x03", 7), 1U, 256U },
        { std::string("\x02\x2E\x03\x20\x01\x03", 6), 31U, 0U },
        { std::string("\x02\x2E\x03\x22\x01\x03", 6), 33U, 0U },
    };
    for (const Example& example : examples)
    {
        const std::string text    = "ab" + example.bytes + "cd";
        const auto        decoded = DecodeFixedControl(text, 2);
        REQUIRE(decoded.has_value());
        CHECK(decoded->category == example.category);
        CHECK(decoded->key == example.key);
        CHECK(decoded->length == example.bytes.size());
    }

    const std::string malformed[] = {
        std::string("\x02\x2E\x05\x15\xF2\x04\x1B", 7),         // truncated before the terminator
        std::string("\x02\x2E\x05\x15\xF2\x04", 6),             // truncated payload
        std::string("\x02\x2E\x05\x15\xF2\x04\x1B\x04", 8),     // wrong terminator
        std::string("\x02\x2E\x06\x15\xF2\x04\x1B\x01\x03", 9), // extra payload byte
        std::string("\x02\x2E\x03\x00\x01\x03", 6),             // lead 00
        std::string("\x02\x2E\x03\xD8\x01\x03", 6),             // lead D8
        std::string("\x02\x2E\x03\xEF\x01\x03", 6),             // lead EF
        std::string("\x02\x2E\x03\xFF\x01\x03", 6),             // lead FF
        std::string("\x02\x2E\x05\x15\xF2\x00\x1B\x03", 8),     // selected zero byte
        std::string("\x02\x10\x01\x03", 4),                     // another selector
    };
    for (const std::string& bytes : malformed)
    {
        CHECK_FALSE(DecodeFixedControl(bytes, 0).has_value());
    }
}

TEST_CASE("GM q arguments decode one complete control and refuse the rest", "[map][gm][gm-command-parser]")
{
    using namespace bahamut::map;
    const std::string place = std::string("\x02\x2E\x05\x15\xF2\x04\x1B\x03", 8);

    const auto selected = ParseGmCommandArgs(*SplitGmCommandLine("!zone " + place + " 1 2 3"), "qsss");
    REQUIRE(selected.size() == 4);
    REQUIRE(selected[0].kind == GmCommandArg::Kind::FixedControl);
    CHECK(selected[0].category == 20U);
    CHECK(selected[0].key == 1051U);
    CHECK(selected[1].stringValue == "1");
    CHECK(selected[2].stringValue == "2");
    CHECK(selected[3].stringValue == "3");
    CHECK(GmControlRefusal("qsss", selected) ==
          std::optional<std::string>("This command does not accept auto-translate selections; type a name or ID."));

    const auto named = ParseGmCommandArgs(*SplitGmCommandLine("!zone \"Limsa Lominsa\" 1 2 3"), "qsss");
    CHECK(named[0].kind == GmCommandArg::Kind::String);
    CHECK(named[0].stringValue == "Limsa Lominsa");
    CHECK_FALSE(GmControlRefusal("qsss", named).has_value());

    // Payload bytes equal to a space or a quote stay inside one token.
    for (const std::string& control :
         { std::string("\x02\x2E\x03\x20\x01\x03", 6), std::string("\x02\x2E\x03\x22\x01\x03", 6) })
    {
        const auto args = ParseGmCommandArgs(*SplitGmCommandLine("!zone " + control + " 4 5 6"), "qsss");
        REQUIRE(args[0].kind == GmCommandArg::Kind::FixedControl);
        CHECK(args[3].stringValue == "6");
    }

    const auto misplaced = ParseGmCommandArgs(*SplitGmCommandLine("!zone 133 " + place + " 2 3"), "qsss");
    CHECK(misplaced[1].kind == GmCommandArg::Kind::FixedControl);
    CHECK(GmControlRefusal("qsss", misplaced) ==
          std::optional<std::string>("This command does not accept auto-translate selections; type a name or ID."));

    const std::string unsupported[] = {
        std::string("\x02\x2E\x05\x15\xF2\x04\x1B", 7),
        std::string("\x02\x2E\x05\x15\xF2\x04\x1B\x04", 8),
        std::string("\x02\x2E\x06\x15\xF2\x04\x1B\x01\x03", 9),
        std::string("\x02\x2E\x03\x00\x01\x03", 6),
        std::string("\x02\x2E\x03\xD8\x01\x03", 6),
        std::string("\x02\x2E\x03\xEF\x01\x03", 6),
        std::string("\x02\x2E\x03\xFF\x01\x03", 6),
        std::string("\x02\x2E\x05\x15\xF2\x00\x1B\x03", 8),
        std::string("\x02\x10\x01\x03", 4),
        "\"" + place + "\"",
        "Limsa" + place,
        place + "tail",
        "\"Limsa\"" + place,
        "1 2 3 4 " + place,
    };
    for (const std::string& text : unsupported)
    {
        const auto line = SplitGmCommandLine("!zone " + text);
        REQUIRE(line.has_value());
        const auto args = ParseGmCommandArgs(*line, "qsss");
        REQUIRE(args.size() == 4);
        CHECK(std::any_of(args.begin(), args.end(), [](const GmCommandArg& arg)
                          {
                              return arg.kind == GmCommandArg::Kind::UnsupportedControl;
                          }));
        const auto refusal = GmControlRefusal("qsss", args);
        REQUIRE(refusal.has_value());
        CHECK(*refusal == "Unsupported auto-translate control.");
    }

    // Arguments after an unsupported control are Nil.
    const auto stopped =
        ParseGmCommandArgs(*SplitGmCommandLine(std::string("!zone 133 \x02\x10\x01\x03 2 3", 18)), "qsss");
    CHECK(stopped[0].stringValue == "133");
    CHECK(stopped[1].kind == GmCommandArg::Kind::UnsupportedControl);
    CHECK(stopped[2].kind == GmCommandArg::Kind::Nil);
    CHECK(stopped[3].kind == GmCommandArg::Kind::Nil);
}

TEST_CASE("GM r arguments take the rest of the line", "[map][gm][gm-command-parser]")
{
    using namespace bahamut::map;
    const std::string place = std::string("\x02\x2E\x05\x15\xF2\x04\x1B\x03", 8);
    const auto        parse = [](const std::string& text)
    {
        const auto line = SplitGmCommandLine("!zone " + text);
        REQUIRE(line.has_value());
        return ParseGmCommandArgs(*line, "rs");
    };

    for (const char* text : { "Central Shroud", "Central_Shroud", "133", "Central Shroud 1 2 3", "133 1 2 3", "Central Shroud 1 2" })
    {
        const auto args = parse(text);
        REQUIRE(args.size() == 2);
        CHECK(args[0].kind == GmCommandArg::Kind::String);
        CHECK(args[0].stringValue == text);
        CHECK(args[1].kind == GmCommandArg::Kind::Nil);
    }

    const auto quoted = parse("\"Central Shroud\" 1 2 3");
    CHECK(quoted[0].stringValue == "Central Shroud");
    CHECK(quoted[1].stringValue == "1 2 3");
    const auto quotedAlone = parse("\"Central Shroud\"");
    CHECK(quotedAlone[0].stringValue == "Central Shroud");
    CHECK(quotedAlone[1].kind == GmCommandArg::Kind::Nil);
    // A quote that does not close, or has text glued after it, stays plain text.
    CHECK(parse("\"Central Shroud")[0].stringValue == "\"Central Shroud");
    CHECK(parse("\"Central Shroud\"x")[0].stringValue == "\"Central Shroud\"x");

    CHECK(parse("")[0].kind == GmCommandArg::Kind::Nil);

    const auto selected = parse(place + " 1 2 3");
    REQUIRE(selected[0].kind == GmCommandArg::Kind::FixedControl);
    CHECK(selected[0].category == 20U);
    CHECK(selected[0].key == 1051U);
    CHECK(selected[1].stringValue == "1 2 3");
    CHECK_FALSE(GmControlRefusal("rs", selected).has_value());
    CHECK(parse(place)[1].kind == GmCommandArg::Kind::Nil);

    // A control anywhere but the start, or one that is not complete, is unsupported.
    const std::string unsupported[] = {
        std::string("\x02\x2E\x05\x15\xF2\x04\x1B\x04", 8),
        place + "tail",
        "Limsa" + place,
        "133 " + place,
        "\"Limsa\"" + place,
        "\"" + place + "\"",
        "Limsa Lominsa 1 2 " + place,
        "\"Limsa Lominsa\" " + std::string("\x02\x10\x01\x03", 4),
    };
    for (const std::string& text : unsupported)
    {
        const auto args = parse(text);
        REQUIRE(args.size() == 2);
        CHECK(args[0].kind == GmCommandArg::Kind::UnsupportedControl);
        CHECK(GmControlRefusal("rs", args) == std::optional<std::string>("Unsupported auto-translate control."));
    }

    // Any other control byte leaves every argument Nil.
    const auto bell = parse("Limsa\x01Lominsa");
    CHECK(bell[0].kind == GmCommandArg::Kind::Nil);
    CHECK(bell[1].kind == GmCommandArg::Kind::Nil);
}

TEST_CASE("GM control bytes are escaped for audit rows and logs", "[map][gm][gm-command-parser]")
{
    using namespace bahamut::map;

    CHECK(EscapeGmControlBytes("!zone 133") == "!zone 133");
    CHECK(EscapeGmControlBytes("!additem \"Bronze Dagger\"") == "!additem \"Bronze Dagger\"");
    // Well-formed multibyte UTF-8 passes through unchanged.
    CHECK(EscapeGmControlBytes("\xC3\xA9\xE3\x81\x82\xF0\x9F\x98\x80") == "\xC3\xA9\xE3\x81\x82\xF0\x9F\x98\x80");
    // [20,1051]: STX, the selector, the extended F2 lead and ETX are all escaped.
    CHECK(EscapeGmControlBytes(std::string("!zone \x02\x2E\x05\x15\xF2\x04\x1B\x03", 14)) ==
          "!zone \\x02.\\x05\\x15\\xF2\\x04\\x1B\\x03");
    // A terminal escape sequence loses its ESC byte.
    CHECK(EscapeGmControlBytes("a\x1B[2Jb") == "a\\x1B[2Jb");
    CHECK(EscapeGmControlBytes("\x7F") == "\\x7F");
    // Overlong, surrogate and truncated sequences are escaped byte by byte.
    CHECK(EscapeGmControlBytes("\xC0\xAF") == "\\xC0\\xAF");
    CHECK(EscapeGmControlBytes("\xED\xA0\x80") == "\\xED\\xA0\\x80");
    CHECK(EscapeGmControlBytes("\xE3\x81") == "\\xE3\\x81");
}
