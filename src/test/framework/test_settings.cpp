#include "framework/test_settings.h"

#include <stdexcept>
#include <type_traits>
#include <utility>

namespace bahamut::test
{

SettingsScopeManager::Scope::Scope(SettingsScopeManager* manager)
: manager_(manager)
{
}

SettingsScopeManager::Scope::~Scope()
{
    manager_->EndScope();
}

SettingsScopeManager::SettingsScopeManager(sol::state& lua)
: lua_(lua)
{
}

SettingsScopeManager::Scope SettingsScopeManager::BeginScope()
{
    scopes_.emplace_back();
    return Scope(this);
}

sol::object SettingsScopeManager::GetSetting(const std::string& key) const
{
    const auto it = settings::settingsMap.find(key);
    if (it == settings::settingsMap.end())
    {
        throw std::invalid_argument("unknown setting: " + key);
    }

    return std::visit(
        [this](const auto& value) -> sol::object
        {
            return sol::make_object(lua_, value);
        },
        it->second);
}

void SettingsScopeManager::SetSetting(const std::string& key, const sol::object& value)
{
    // Validate every condition before taking a snapshot or mutating the
    // process-global map. Lua numbers intentionally map to settings doubles.
    if (scopes_.empty())
    {
        throw std::logic_error("setSetting requires an active test execution scope");
    }

    if (!settings::settingsMap.contains(key))
    {
        throw std::invalid_argument("unknown setting: " + key);
    }

    settings::SettingsVariant converted;
    if (!value.valid())
    {
        throw std::invalid_argument("unsupported setting value for: " + key);
    }

    switch (value.get_type())
    {
        case sol::type::boolean:
            converted = value.as<bool>();
            break;
        case sol::type::number:
            converted = value.as<double>();
            break;
        case sol::type::string:
            converted = value.as<std::string>();
            break;
        default:
            throw std::invalid_argument("unsupported setting value for: " + key);
    }

    ScopeState&            scope    = scopes_.back();
    const OriginalSetting& original = SnapshotIfNeeded(scope, key);
    std::visit(
        [&key](const auto& held)
        {
            settings::Set(key, held);
        },
        converted);
    PublishSetting(original.domain, original.name, converted);
}

void SettingsScopeManager::EndScope() noexcept
{
    static_assert(std::is_nothrow_move_assignable_v<settings::SettingsVariant>);

    ScopeState& scope = scopes_.back();
    for (auto& [key, original] : scope.originals)
    {
        auto current    = settings::settingsMap.find(key);
        current->second = std::move(original.value);
        settings::detail::generation.fetch_add(1, std::memory_order_release);
        PublishSetting(original.domain, original.name, current->second);
    }

    scopes_.pop_back();
}

const SettingsScopeManager::OriginalSetting& SettingsScopeManager::SnapshotIfNeeded(
    ScopeState&        scope,
    const std::string& key)
{
    if (const auto existing = scope.originals.find(key); existing != scope.originals.end())
    {
        return existing->second;
    }

    const std::size_t separator = key.find('.');
    if (separator == std::string::npos)
    {
        throw std::invalid_argument("setting key has no domain: " + key);
    }

    auto [inserted, unused] = scope.originals.emplace(
        key,
        OriginalSetting{
            .domain = key.substr(0, separator),
            .name   = key.substr(separator + 1),
            .value  = settings::settingsMap.at(key),
        });
    static_cast<void>(unused);
    return inserted->second;
}

void SettingsScopeManager::PublishSetting(
    const std::string&               domain,
    const std::string&               name,
    const settings::SettingsVariant& value) const noexcept
{
    lua_State* state = lua_.lua_state();
    const int  top   = lua_gettop(state);

    lua_getglobal(state, "bahamut");
    if (!lua_istable(state, -1))
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setglobal(state, "bahamut");
    }

    lua_getfield(state, -1, "settings");
    if (!lua_istable(state, -1))
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, -3, "settings");
    }

    lua_getfield(state, -1, domain.c_str());
    if (!lua_istable(state, -1))
    {
        lua_pop(state, 1);
        lua_newtable(state);
        lua_pushvalue(state, -1);
        lua_setfield(state, -3, domain.c_str());
    }

    if (const bool* boolValue = std::get_if<bool>(&value))
    {
        lua_pushboolean(state, *boolValue ? 1 : 0);
    }
    else if (const double* numberValue = std::get_if<double>(&value))
    {
        lua_pushnumber(state, *numberValue);
    }
    else if (const std::string* stringValue = std::get_if<std::string>(&value))
    {
        lua_pushlstring(state, stringValue->data(), stringValue->size());
    }
    lua_setfield(state, -2, name.c_str());
    lua_settop(state, top);
}

} // namespace bahamut::test
