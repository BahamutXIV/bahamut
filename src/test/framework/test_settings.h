#pragma once

#include "settings.h"

#include <sol/sol.hpp>

#include <string>
#include <unordered_map>
#include <vector>

namespace bahamut::test
{

// Owns the temporary settings operations made by one Lua test or suite. A
// scope snapshots each key on its first write and restores that snapshot when
// the scope is destroyed.
class SettingsScopeManager
{
private:
    struct OriginalSetting
    {
        std::string               domain;
        std::string               name;
        settings::SettingsVariant value;
    };

    struct ScopeState
    {
        std::unordered_map<std::string, OriginalSetting> originals;
    };

public:
    class Scope
    {
    public:
        Scope(const Scope&)            = delete;
        Scope& operator=(const Scope&) = delete;
        Scope(Scope&&)                 = delete;
        Scope& operator=(Scope&&)      = delete;
        ~Scope();

    private:
        friend class SettingsScopeManager;

        explicit Scope(SettingsScopeManager* manager);

        SettingsScopeManager* manager_{};
    };

    explicit SettingsScopeManager(sol::state& lua);

    [[nodiscard]] Scope BeginScope();

    [[nodiscard]] sol::object GetSetting(const std::string& key) const;
    void                      SetSetting(const std::string& key, const sol::object& value);

private:
    void                                 EndScope() noexcept;
    [[nodiscard]] const OriginalSetting& SnapshotIfNeeded(
        ScopeState&        scope,
        const std::string& key);
    void PublishSetting(
        const std::string&               domain,
        const std::string&               name,
        const settings::SettingsVariant& value) const noexcept;

    sol::state&             lua_;
    std::vector<ScopeState> scopes_;
};

} // namespace bahamut::test
