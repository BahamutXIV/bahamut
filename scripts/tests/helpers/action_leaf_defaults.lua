-----------------------------------
-- Action Leaf Default Hook
-- Specs that load an action leaf with loadfile or dofile bypass the native
-- script cache, which installs the default battle hook on a leaf that omits
-- it. This mirrors DefaultActionHookName and InstallDefaultActionHook in
-- src/common/lua/lua_host.cpp: the folder picks the hook name, and the
-- player-folder default.lua fallbacks stay hookless. The native module
-- override tests pin the host behavior, so a drift in either shows up there.
-----------------------------------

local defaults = {}

local function hookName(key)
    if key:find('^actions/mobskills/') then
        return 'onMobBattleCommand'
    end

    if key:find('/default$') then
        return nil
    end

    for _, folder in ipairs({ 'actions/abilities/', 'actions/spells/', 'actions/weaponskills/' }) do
        if key:find('^' .. folder) then
            return 'onBattleCommand'
        end
    end

    return nil
end

-- key is the cache key without extension, for example 'actions/mobskills/default'.
-- bahamutTable supplies actions.run at call time, as the host's global does.
function defaults.install(key, leaf, bahamutTable)
    local name = hookName(key)
    if name ~= nil and rawget(leaf, name) == nil then
        leaf[name] = function(source, target, command)
            return bahamutTable.actions.run(leaf, source, target, command)
        end
    end

    return leaf
end

return defaults
