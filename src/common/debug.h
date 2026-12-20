#pragma once

#include <string>

namespace bahamut::debug
{

// Installs the process crash handlers; per-OS implementation.
void Init(const std::string& serviceName);

} // namespace bahamut::debug
