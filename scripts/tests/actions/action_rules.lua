-----------------------------------
-- Spec: Action Rules
-- The stage registry the action adapter consults (scripts/globals/action_rules.lua)
-- and the rules the class and job modules register with it.
-----------------------------------

describe('action rule registry', function()
    local function newEnv()
        local env = setmetatable({ bahamut = {} }, { __index = _G })
        env._G = env
        local function load(path)
            local chunk, err = loadfile('scripts/' .. path)
            assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
            setfenv(chunk, env)
            return chunk()
        end
        -- Like the host's require, a sandbox sees the registry through its return value.
        env.require = function(name)
            return load(name .. '.lua')
        end
        return env, load
    end

    local function names(rules, stage)
        local result = {}
        for _, entry in ipairs(rules.stages[stage]) do
            result[#result + 1] = entry.order .. ':' .. entry.name
        end

        return table.concat(result, ' ')
    end

    local function fails(fn, fragment)
        local ok, err = pcall(fn)
        assert(not ok, 'expected an error containing ' .. fragment)
        assert(tostring(err):find(fragment, 1, true), 'expected "' .. fragment .. '" in: ' .. tostring(err))
    end

    local noop = function() end

    -- Registers one source's rules in a single committed set.
    local function register(rules, source, entries)
        local registration = rules.begin(source)
        for _, entry in ipairs(entries) do
            registration.add(entry[1], entry[2], entry[3], entry[4] or noop)
        end

        registration.commit()
    end

    it('starts every stage empty', function()
        local env = newEnv()
        local rules = env.require('globals/action_rules')
        for stage, list in pairs(rules.stages) do
            assert(#list == 0, stage .. ' should start with no rules')
        end

        assert(rules.stages.enmity ~= nil and rules.stages.critRamp ~= nil)
    end)

    it('lists rules by ascending order whatever the registration order', function()
        local env = newEnv()
        local rules = env.require('globals/action_rules')
        register(rules, 'a', { { 'enmity', 30, 'third' }, { 'enmity', 10, 'first' }, { 'enmity', 20, 'second' } })
        assert(names(rules, 'enmity') == '10:first 20:second 30:third', names(rules, 'enmity'))
    end)

    it('refuses a second source at a taken order or name and changes nothing', function()
        local env = newEnv()
        local rules = env.require('globals/action_rules')
        register(rules, 'a', { { 'enmity', 10, 'first' } })
        local registration = rules.begin('b')
        registration.add('healAmount', 10, 'fine', noop)
        registration.add('enmity', 10, 'other', noop)
        fails(function() registration.commit() end, 'order 10 is taken by first')
        assert(names(rules, 'enmity') == '10:first' and names(rules, 'healAmount') == '', 'a refused set adds nothing')

        registration = rules.begin('b')
        registration.add('enmity', 20, 'first', noop)
        fails(function() registration.commit() end, 'first is already registered by a')
        register(rules, 'b', { { 'healAmount', 10, 'other' } })
    end)

    it('refuses a set that repeats an order or a name in one stage', function()
        local env = newEnv()
        local rules = env.require('globals/action_rules')
        local registration = rules.begin('a')
        registration.add('enmity', 10, 'one', noop)
        registration.add('enmity', 10, 'two', noop)
        fails(function() registration.commit() end, 'order 10 is taken by one')
        registration = rules.begin('a')
        registration.add('enmity', 10, 'one', noop)
        registration.add('enmity', 20, 'one', noop)
        fails(function() registration.commit() end, 'one is listed twice')
        assert(names(rules, 'enmity') == '')
    end)

    it('replaces a source set as a whole when it commits again', function()
        local env = newEnv()
        local rules = env.require('globals/action_rules')
        local new = function() return 'new' end
        register(rules, 'a', { { 'enmity', 10, 'a.rule' }, { 'enmity', 20, 'a.gone' }, { 'healAmount', 10, 'a.heal' } })
        register(rules, 'b', { { 'enmity', 30, 'b.rule' } })
        -- Removed: a.gone and a.heal. Renamed at its own order: a.rule. Moved: to another stage.
        register(rules, 'a', { { 'enmity', 10, 'a.renamed', new }, { 'spellDamage', 10, 'a.rule' } })
        assert(names(rules, 'enmity') == '10:a.renamed 30:b.rule', names(rules, 'enmity'))
        assert(names(rules, 'healAmount') == '' and names(rules, 'spellDamage') == '10:a.rule')
        assert(rules.stages.enmity[1].rule() == 'new', 'the reload should replace the function')
    end)

    it('keeps the previous set when a reload fails or is refused', function()
        local env = newEnv()
        local rules = env.require('globals/action_rules')
        register(rules, 'a', { { 'enmity', 10, 'a.first' }, { 'enmity', 20, 'a.second' } })
        register(rules, 'b', { { 'enmity', 30, 'b.rule' } })
        local before = '10:a.first 20:a.second 30:b.rule'

        -- A module that fails before its commit never replaces anything.
        local registration = rules.begin('a')
        registration.add('enmity', 10, 'a.partial', noop)
        assert(names(rules, 'enmity') == before)

        registration = rules.begin('a')
        registration.add('enmity', 30, 'a.collides', noop)
        fails(function() registration.commit() end, 'order 30 is taken by b.rule')
        assert(names(rules, 'enmity') == before)
        fails(function() rules.begin('a').add('enmity', 5, 'bad', 7) end, 'must be a function')
        assert(names(rules, 'enmity') == before)
    end)

    it('keeps its lists and sources when the registry file reloads', function()
        local env, load = newEnv()
        local rules = env.require('globals/action_rules')
        local list = rules.stages.enmity
        register(rules, 'a', { { 'enmity', 10, 'a' } })
        local reloaded = load('globals/action_rules.lua')
        assert(reloaded == rules and rules.stages.enmity == list and #list == 1)
        assert(rules.sources.a == true)
    end)

    it('refuses an unknown stage, a fractional order and a rule of the wrong shape', function()
        local env = newEnv()
        local rules = env.require('globals/action_rules')
        local registration = rules.begin('a')
        fails(function() registration.add('nowhere', 10, 'a', noop) end, 'unknown action rule stage nowhere')
        fails(function() registration.add('enmity', 1.5, 'a', noop) end, 'whole-number order')
        fails(function() registration.add('enmity', 10, 'a', {}) end, 'must be a function')
        fails(function() registration.add('critRamp', 10, 'a', noop) end, 'must be a table')
        fails(function() registration.add('critRamp', 10, 'a', { read = noop }) end, 'needs a spend function')
        fails(function() registration.add('enmity', 10, '', noop) end, 'needs a name')
        fails(function() rules.begin('') end, 'needs a module name')
        registration.commit()
        assert(#rules.stages.enmity == 0 and #rules.stages.critRamp == 0)
    end)

    -- Every owner registers once per stage; the other half of each pair is the
    -- order the adapter walks them in.
    local owners =
    {
        sourceView = '10:conjurer.clericStance',
        commandStart = '10:thaumaturge.darkSeal',
        playerCommandStart = '10:archer.barrage 20:lancer.keenFlurry 30:lancer.bloodForBlood ' ..
            '40:archer.quellingStrike 50:archer.ragingStrike 60:lancer.powerSurge',
        physicalAttackScale = '10:archer.ragingStrike',
        forcedCrit = '10:warrior.mightyStrikes',
        physicalMiss = '10:archer.ragingStrike',
        physicalHit = '10:archer.ragingStrike',
        enmity = '10:warrior.antagonize 20:conjurer.shroudOfSaints 30:gladiator.flashSentinel',
        autoAttackEnmity = '10:archer.ragingStrike 20:archer.quellingStrike',
        magicBaseScale = '10:thaumaturge.brinkOfDeath',
        magicAttackPower = '10:conjurer.clericStance',
        healAmount = '10:conjurer.clericStance',
        spellDamage = '10:conjurer.clericStance',
        critRamp = '10:thaumaturge.excruciate',
        statusAccuracy = '10:thaumaturge.sleepLine',
        statusChanceBonus = '10:gladiator.mobBlind',
        statusMarker = '10:thaumaturge.siphonMark',
    }
    local actionOwners = dofile('scripts/tests/helpers/action_owners.lua')
    local modules = {}
    for index, path in ipairs(actionOwners.paths) do
        modules[index] = (path:gsub('^scripts/', ''))
    end

    local function assertOwners(rules)
        for stage in pairs(rules.stages) do
            assert(names(rules, stage) == (owners[stage] or ''),
                stage .. ' should list "' .. (owners[stage] or '') .. '", got "' .. names(rules, stage) .. '"')
        end
    end

    it('registers each owner exactly once however often its module loads', function()
        local env, load = newEnv()
        for _ = 1, 2 do
            for _, path in ipairs(modules) do
                load(path)
            end

            load('globals/actions.lua')
        end

        assertOwners(env.bahamut.actionRules)
    end)

    it('registers the same rules whether the adapter or the owners load first', function()
        local ownersFirst, loadOwnersFirst = newEnv()
        for _, path in ipairs(modules) do
            loadOwnersFirst(path)
        end

        loadOwnersFirst('globals/actions.lua')
        assertOwners(ownersFirst.bahamut.actionRules)

        local adapterFirst, loadAdapterFirst = newEnv()
        loadAdapterFirst('globals/actions.lua')
        for _, path in ipairs(modules) do
            loadAdapterFirst(path)
        end

        assertOwners(adapterFirst.bahamut.actionRules)
    end)

    -- The host loads each file once and keeps its value in package.loaded; the
    -- sandbox below does the same with a private package table.
    local function newHostEnv()
        local env, load = newEnv()
        env.package = { loaded = {} }
        local runs = {}
        local failing
        env.require = function(name)
            local cached = env.package.loaded[name]
            if cached ~= nil then
                return cached
            end

            if name == failing then
                assert(false, 'boom in ' .. name)
            end

            runs[#runs + 1] = name
            local value = load(name .. '.lua')
            env.package.loaded[name] = value == nil and true or value
            return env.package.loaded[name]
        end

        return env, load, runs, function(name) failing = name end
    end

    it('reloads the registered owners in name order when the adapter or the registry reloads', function()
        for _, reloaded in ipairs({ 'globals/actions.lua', 'globals/action_rules.lua' }) do
            local env, load, runs = newHostEnv()
            env.require('globals/class_utils/thaumaturge')
            env.require('globals/class_utils/archer')
            env.require('globals/actions')
            local rules = env.bahamut.actionRules
            local before = names(rules, 'playerCommandStart') .. '|' .. names(rules, 'commandStart')
            for index = #runs, 1, -1 do
                runs[index] = nil
            end

            load(reloaded)
            assert(table.concat(runs, ' ') == 'globals/class_utils/archer globals/class_utils/thaumaturge',
                reloaded .. ' reloaded: ' .. table.concat(runs, ' '))
            assert(before == names(rules, 'playerCommandStart') .. '|' .. names(rules, 'commandStart'))
            assert(env.package.loaded['globals/class_utils/archer'] ~= nil)
        end
    end)

    it('leaves a first load and an unloaded owner alone', function()
        local env, load, runs = newHostEnv()
        env.require('globals/class_utils/archer')
        env.package.loaded['globals/class_utils/archer'] = nil
        for index = #runs, 1, -1 do
            runs[index] = nil
        end

        load('globals/actions.lua')
        assert(#runs == 0, 'a first load of the adapter reloads nothing: ' .. table.concat(runs, ' '))
        env.package.loaded['globals/actions'] = true
        load('globals/actions.lua')
        assert(#runs == 0, 'an owner the host never loaded is not required')
    end)

    it('stops a reload at a failing owner and keeps its previous rules', function()
        local env, load, runs, failOn = newHostEnv()
        env.require('globals/class_utils/archer')
        env.require('globals/class_utils/thaumaturge')
        env.require('globals/actions')
        local rules = env.bahamut.actionRules
        local before = names(rules, 'playerCommandStart')
        for index = #runs, 1, -1 do
            runs[index] = nil
        end

        failOn('globals/class_utils/archer')
        fails(function() load('globals/actions.lua') end, 'boom in globals/class_utils/archer')
        assert(#runs == 0 and names(rules, 'playerCommandStart') == before)
        assert(env.package.loaded['globals/class_utils/archer'] ~= nil, 'the loaded entry is restored')
        failOn(nil)
        load('globals/actions.lua')
        assert(#runs == 2, 'a later reload runs every owner again')
    end)
end)
