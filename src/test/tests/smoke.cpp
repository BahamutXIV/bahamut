#include <catch2/catch_test_macros.hpp>

#include <string_view>

#include "harness/require.h"
#include "version.h"

TEST_CASE("Project build metadata is configured", "[core][misc][smoke]")
{
    BAHAMUT_REQUIRE(bahamut::ProjectName() == std::string_view{ "BahamutXIV" }, "unexpected project name");
    BAHAMUT_REQUIRE(!bahamut::ProjectVersion().empty(), "empty project version");
    BAHAMUT_REQUIRE(bahamut::ProjectVersion().find('@') == std::string_view::npos, "unconfigured project version");
    BAHAMUT_REQUIRE(!bahamut::ProjectBranch().empty(), "empty project branch");
    BAHAMUT_REQUIRE(bahamut::ProjectBranch().find('@') == std::string_view::npos, "unconfigured project branch");
    BAHAMUT_REQUIRE(!bahamut::ProjectCommitDate().empty(), "empty project commit date");
    BAHAMUT_REQUIRE(bahamut::ProjectCommitDate().find('@') == std::string_view::npos, "unconfigured project commit date");
}
