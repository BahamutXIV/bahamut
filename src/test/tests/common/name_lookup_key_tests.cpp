#include <catch2/catch_test_macros.hpp>

#include <string>

#include "harness/require.h"
#include "lua/name_lookup_key.h"

namespace
{

using bahamut::lua::NameLookupKey;

TEST_CASE("Name lookup key gives city spellings one key", "[common][name-lookup-key]")
{
    BAHAMUT_REQUIRE(NameLookupKey("Limsa Lominsa") == "LIMSA_LOMINSA", "a spaced name should key with an underscore");
    BAHAMUT_REQUIRE(NameLookupKey("Limsa_Lominsa") == "LIMSA_LOMINSA", "an underscored name should key the same as a spaced one");
    BAHAMUT_REQUIRE(NameLookupKey("Ul'dah") == "ULDAH", "an apostrophe should be dropped without a separator");
}

TEST_CASE("Name lookup key trims and collapses separator runs", "[common][name-lookup-key]")
{
    BAHAMUT_REQUIRE(NameLookupKey("  Limsa Lominsa\t") == "LIMSA_LOMINSA", "surrounding whitespace should be trimmed");
    BAHAMUT_REQUIRE(NameLookupKey("_Limsa_Lominsa_") == "LIMSA_LOMINSA", "surrounding underscores should be trimmed");
    BAHAMUT_REQUIRE(NameLookupKey("Limsa \t__ Lominsa") == "LIMSA_LOMINSA", "a mixed separator run should collapse to one underscore");
    BAHAMUT_REQUIRE(NameLookupKey("Limsa ' Lominsa") == "LIMSA_LOMINSA", "a dropped apostrophe should not merge the separators around it");
}

TEST_CASE("Name lookup key is empty for empty and apostrophe-only input", "[common][name-lookup-key]")
{
    BAHAMUT_REQUIRE(NameLookupKey("").empty(), "an empty name should key empty");
    BAHAMUT_REQUIRE(NameLookupKey(" _ \t").empty(), "a separator-only name should key empty");
    BAHAMUT_REQUIRE(NameLookupKey("'").empty(), "an apostrophe-only name should key empty");
    BAHAMUT_REQUIRE(NameLookupKey("''' '").empty(), "apostrophes and spaces should key empty");
}

TEST_CASE("Name lookup key keeps hyphens and digits", "[common][name-lookup-key]")
{
    BAHAMUT_REQUIRE(NameLookupKey("Fire-Resistance Potion 2") == "FIRE-RESISTANCE_POTION_2", "a hyphen should be kept in the key");
    BAHAMUT_REQUIRE(NameLookupKey("fire - resistance") == "FIRE_-_RESISTANCE", "a spaced hyphen should keep its separators");
}

} // namespace
