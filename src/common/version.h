#pragma once

#include <string_view>

namespace bahamut
{

std::string_view ProjectName();
std::string_view ProjectVersion();
std::string_view ProjectBranch();
std::string_view ProjectCommitDate();

} // namespace bahamut
