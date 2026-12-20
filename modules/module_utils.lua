-----------------------------------
-- MODULE HELPERS
-----------------------------------
-- The override engine is loaded explicitly before enabled modules by
-- LoadMapContentModules (src/map/content_module_loader.cpp).
-- See modules/README.md for lifecycle and override contracts.
-----------------------------------

bahamut = bahamut or {}
bahamut.module = bahamut.module or {}

-----------------------------------
-- Module state
-----------------------------------

bahamut.module._byName = bahamut.module._byName or {}
bahamut.module._overridesByKey = bahamut.module._overridesByKey or {}
bahamut.module._dirtyTargets = bahamut.module._dirtyTargets or {}
-- Tokens preserve manifest precedence across hot reloads.
bahamut.module._tokens = bahamut.module._tokens or {}
bahamut.module._nextToken = bahamut.module._nextToken or 1
bahamut.module._nextSeq = bahamut.module._nextSeq or 1
-- setfenv mutates functions, so the owner map rejects reuse and preserves super.
bahamut.module._fnOwners = bahamut.module._fnOwners or setmetatable({}, { __mode = 'k' })
-- One loader-owned transaction keeps registrations private until commit.
bahamut.module._stage = nil

local Module = {}
Module.__index = Module

-----------------------------------
-- Path helpers
-----------------------------------

-- Rejects invalid paths before registration. Returns a lowercase cache key and
-- a case-preserved raw path through bahamut.normalizeScriptPath.
local function normalizeScriptPath(moduleName, path)
    local cacheKey, rawPath = bahamut.normalizeScriptPath(tostring(path or ''))
    if not cacheKey then
        error(string.format(
            "bahamut.module '%s': invalid override path '%s'",
            tostring(moduleName), tostring(path)))
    end

    return cacheKey, rawPath
end

-- Script-cache records rebuild on the next dispatch; actor-template chains
-- cannot be unwound and require a restart.
local function removeModuleRecords(name)
    for key, records in pairs(bahamut.module._overridesByKey) do
        local kept = {}
        for _, record in ipairs(records) do
            if record.moduleName == name then
                bahamut.module._fnOwners[record.fn] = nil
                if record.appliedTo == 'scriptCache' then
                    bahamut.module._dirtyTargets[key] = true
                elseif record.appliedTo == 'actorTemplate' then
                    print(string.format(
                        "[module] restart required: '%s' override of '%s' is already applied to an actor template",
                        name, key))
                end
            else
                kept[#kept + 1] = record
            end
        end

        bahamut.module._overridesByKey[key] = kept
    end
end

-- Actor-template lookup is case-insensitive while retaining its canonical path.
local function findActorTemplate(rawPath)
    local templates = bahamut.actorTemplate and bahamut.actorTemplate._byClassPath
    if not templates then
        return nil, nil
    end

    local direct = templates[rawPath]
    if direct then
        return direct, rawPath
    end

    local wanted = rawPath:lower()
    for candidate, entity in pairs(templates) do
        if candidate:lower() == wanted then
            return entity, candidate
        end
    end

    return nil, nil
end

-----------------------------------
-- Module object
-----------------------------------

-- Public: bahamut.module.new(name) returns a module object.
function bahamut.module.new(name)
    if type(name) ~= 'string' or name == '' then
        error(string.format(
            'bahamut.module.new: module name must be a non-empty string, got %s',
            tostring(name)))
    end

    local stage = bahamut.module._stage
    if stage then
        local kept = {}
        for _, record in ipairs(stage.records) do
            if record.moduleName == name then
                stage.fnOwners[record.fn] = nil
            else
                kept[#kept + 1] = record
            end
        end

        stage.records = kept

        if not stage.moduleObjects[name] then
            stage.moduleOrder[#stage.moduleOrder + 1] = name
        end

        local moduleObject = setmetatable({ name = name, _stage = stage }, Module)
        stage.moduleObjects[name] = moduleObject
        return moduleObject
    end

    if bahamut.module._byName[name] then
        removeModuleRecords(name)
    end

    if not bahamut.module._tokens[name] then
        bahamut.module._tokens[name] = bahamut.module._nextToken
        bahamut.module._nextToken = bahamut.module._nextToken + 1
    end

    local moduleObject = setmetatable({ name = name }, Module)
    bahamut.module._byName[name] = moduleObject
    return moduleObject
end

-----------------------------------
-- Override helper
-----------------------------------

-- The action dispatcher treats an absent Prepare or Start hook as 0, so super
-- for one returns 0 and arithmetic on it works. Other absent targets get nil.
local ZERO_BASE_HOOKS =
{
    onAbilityPrepare = true,
    onAbilityStart = true,
    onMagicPrepare = true,
    onMagicStart = true,
    onWeaponSkillPrepare = true,
    onWeaponSkillStart = true,
}

-- Chain fn onto t[name], exposing the previous implementation as super.
local function applyOverride(t, name, fn)
    local old = t[name]
    if old == nil then
        if ZERO_BASE_HOOKS[name] then
            old = function() return 0 end
        else
            old = function() end
        end
    end

    local env = { super = old }
    local ok, oldEnv = pcall(getfenv, old)
    setmetatable(env, { __index = ok and oldEnv or _G })

    setfenv(fn, env)
    t[name] = fn
end

-- Public: queue an override and apply it immediately when its target is cached.
function Module:override(path, functionName, fn)
    -- Validate before a pending record can reach dispatch.
    if type(functionName) ~= 'string' or functionName == '' then
        error(string.format(
            "bahamut.module '%s': override functionName must be a non-empty string, got %s",
            self.name, tostring(functionName)))
    end

    if type(fn) ~= 'function' then
        error(string.format(
            "bahamut.module '%s': override replacement for '%s' must be a function, got %s",
            self.name, functionName, tostring(fn)))
    end

    local stage = rawget(self, '_stage')
    if stage and bahamut.module._stage ~= stage then
        error(string.format(
            "bahamut.module '%s': registration transaction is no longer active",
            self.name))
    end

    if bahamut.module._fnOwners[fn] or (stage and stage.fnOwners[fn]) then
        error(string.format(
            "bahamut.module '%s': override function for '%s' is already registered elsewhere; pass a fresh function per override (setfenv would rebind the other override's super)",
            self.name, functionName))
    end

    local key, rawPath = normalizeScriptPath(self.name, path)
    local record =
    {
        moduleName = self.name,
        key = key,
        rawPath = rawPath,
        functionName = functionName,
        fn = fn,
        applied = false,
        appliedTo = nil,
    }

    if stage then
        stage.fnOwners[fn] = true
        stage.records[#stage.records + 1] = record
        return
    end

    bahamut.module._fnOwners[fn] = true
    record.token = bahamut.module._tokens[self.name]
    record.seq = bahamut.module._nextSeq
    bahamut.module._nextSeq = bahamut.module._nextSeq + 1

    local records = bahamut.module._overridesByKey[key]
    if not records then
        records = {}
        bahamut.module._overridesByKey[key] = records
    end

    records[#records + 1] = record

    local scriptCache = bahamut.scriptCache and bahamut.scriptCache._byScriptPath
    local cachedScript = scriptCache and scriptCache[key]
    if cachedScript then
        applyOverride(cachedScript, functionName, fn)
        record.applied = true
        record.appliedTo = 'scriptCache'
        return
    end

    local entity, canonicalPath = findActorTemplate(rawPath)
    if entity then
        record.rawPath = canonicalPath
        applyOverride(entity, functionName, fn)
        record.applied = true
        record.appliedTo = 'actorTemplate'
    end
end

-----------------------------------
-- Cache hooks
-----------------------------------

-- C++ hook from LuaHost::LoadScriptCached: apply all records to a fresh cache
-- entry in manifest order.
function bahamut.module._onScriptCached(key)
    local records = bahamut.module._overridesByKey[key]
    if not records or #records == 0 then
        return
    end

    local scriptCache = bahamut.scriptCache and bahamut.scriptCache._byScriptPath
    local target = scriptCache and scriptCache[key]
    if not target then
        return
    end

    local sorted = {}
    for index, record in ipairs(records) do
        sorted[index] = record
    end

    table.sort(sorted, function(a, b)
        if a.token ~= b.token then
            return a.token < b.token
        end

        return a.seq < b.seq
    end)

    for _, record in ipairs(sorted) do
        applyOverride(target, record.functionName, record.fn)
        record.applied = true
        record.appliedTo = 'scriptCache'
    end
end

-- C++ hook from LuaHost::ClearScriptCacheEntry: reset applied flags after a
-- cache entry is cleared.
function bahamut.module._onScriptCleared(key)
    local records = bahamut.module._overridesByKey[key]
    if not records then
        return
    end

    for _, record in ipairs(records) do
        record.applied = false
        record.appliedTo = nil
    end
end

-----------------------------------
-- Reload hooks
-----------------------------------

-- C++ brackets both startup loads and reloads with this transaction. Module
-- names may differ from their manifest folder, so the scope is only an
-- operation identity.
function bahamut.module._beginReload(scope)
    if bahamut.module._stage then
        error(string.format(
            "bahamut.module: transaction '%s' started while '%s' is active",
            tostring(scope), tostring(bahamut.module._stage.scope)))
    end

    bahamut.module._stage =
    {
        scope = scope,
        records = {},
        moduleObjects = {},
        moduleOrder = {},
        fnOwners = setmetatable({}, { __mode = 'k' }),
    }
end

local function requireStage(scope)
    local stage = bahamut.module._stage
    if not stage or stage.scope ~= scope then
        error(string.format(
            "bahamut.module: transaction '%s' is not active",
            tostring(scope)))
    end

    return stage
end

function bahamut.module._commitReload(scope)
    local stage = requireStage(scope)

    local actorApplications = {}
    for _, record in ipairs(stage.records) do
        local scriptCache = bahamut.scriptCache and bahamut.scriptCache._byScriptPath
        local cachedScript = scriptCache and scriptCache[record.key]
        if not cachedScript then
            local entity, canonicalPath = findActorTemplate(record.rawPath)
            if entity then
                local hasOldEnv, oldEnv = pcall(getfenv, record.fn)
                actorApplications[#actorApplications + 1] =
                {
                    target = entity,
                    functionName = record.functionName,
                    oldRawValue = rawget(entity, record.functionName),
                    fn = record.fn,
                    hasOldEnv = hasOldEnv,
                    oldEnv = oldEnv,
                }
                local ok, message = pcall(
                    applyOverride, entity, record.functionName, record.fn)
                if not ok then
                    for index = #actorApplications, 1, -1 do
                        local applied = actorApplications[index]
                        rawset(applied.target, applied.functionName, applied.oldRawValue)
                        if applied.hasOldEnv then
                            pcall(setfenv, applied.fn, applied.oldEnv)
                        end
                    end

                    error(message, 0)
                end

                record.rawPath = canonicalPath
                record.applied = true
                record.appliedTo = 'actorTemplate'
            end
        end
    end

    for _, name in ipairs(stage.moduleOrder) do
        if bahamut.module._byName[name] then
            removeModuleRecords(name)
        end

        if not bahamut.module._tokens[name] then
            bahamut.module._tokens[name] = bahamut.module._nextToken
            bahamut.module._nextToken = bahamut.module._nextToken + 1
        end

        local moduleObject = stage.moduleObjects[name]
        moduleObject._stage = nil
        bahamut.module._byName[name] = moduleObject
    end

    for _, record in ipairs(stage.records) do
        record.token = bahamut.module._tokens[record.moduleName]
        record.seq = bahamut.module._nextSeq
        bahamut.module._nextSeq = bahamut.module._nextSeq + 1
        bahamut.module._fnOwners[record.fn] = true

        local records = bahamut.module._overridesByKey[record.key]
        if not records then
            records = {}
            bahamut.module._overridesByKey[record.key] = records
        end

        records[#records + 1] = record

        local scriptCache = bahamut.scriptCache and bahamut.scriptCache._byScriptPath
        local cachedScript = scriptCache and scriptCache[record.key]
        if cachedScript then
            bahamut.module._dirtyTargets[record.key] = true
        end
    end

    bahamut.module._stage = nil
end

function bahamut.module._abortReload(scope)
    requireStage(scope)
    bahamut.module._stage = nil
end

-- Return and clear the script-cache keys LuaHost::DrainModuleDirtyTargets
-- rebuilds after a reload tore down applied overrides.
function bahamut.module._takeDirtyTargets()
    local keys = {}
    for key in pairs(bahamut.module._dirtyTargets) do
        keys[#keys + 1] = key
    end

    bahamut.module._dirtyTargets = {}
    return keys
end

-- Return overrides still waiting for a lazily-loaded target. The map loader
-- reports one only once resolver.ResolveScript also fails.
function bahamut.module._pendingOverrides()
    local pending = {}
    for key, records in pairs(bahamut.module._overridesByKey) do
        for _, record in ipairs(records) do
            if not record.applied then
                pending[#pending + 1] = { module = record.moduleName, path = key }
            end
        end
    end

    return pending
end
