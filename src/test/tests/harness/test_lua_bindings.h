#pragma once

#include <sol/sol.hpp>

namespace bahamut::test
{

class SettingsScopeManager;

void RegisterTestBindings(sol::state& lua, SettingsScopeManager& settingsScopes);

} // namespace bahamut::test
