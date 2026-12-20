-----------------------------------
-- Spec: Retainer Roster Paths
-----------------------------------

describe('retainer hire and release scripts', function()
    dofile('scripts/enum/enpc_class.lua')

    local function loadScript(path, additions)
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print', 'assert',
                'setmetatable', 'getmetatable', 'unpack',
            }) do
            env[name] = _G[name]
        end

        for name, value in pairs(additions or {}) do
            env[name] = value
        end

        setfenv(chunk, env)
        return chunk(), env
    end

    local managerClasses =
    {
        { class = bahamut.enpcClass.URSULIE, first = 3001101, scene = 'rtn0l010' },
        { class = bahamut.enpcClass.THAISIE, first = 3002101, scene = 'rtn0u010' },
        { class = bahamut.enpcClass.GYLES,   first = 3003101, scene = 'rtn0g010' },
    }

    -- Runs the manager talk. options: manager, intro, race, pick, name, final,
    -- hire (the player:hireRetainer result, or a function of its arguments),
    -- canHire (the player:canHireRetainer result; true when omitted).
    local function runManager(options)
        local record =
        {
            clientCalls = {},
            hireCalls = {},
            shown = {},
            namedFor = nil,
            errorArgs = nil,
            ended = false,
        }
        local entity = loadScript('scripts/actor_templates/populace/PopulaceRetainerManager.lua',
            {
                bahamut = { enpcClass = bahamut.enpcClass },
                callClientFunction = function(_player, name, ...)
                    record.clientCalls[#record.clientCalls + 1] = name
                    if name == 'eventTalkStepError' then
                        record.errorArgs = { ... }
                    elseif name == 'newEventTalkStep1' then
                        return options.intro
                    elseif name == 'eventTalkStep2' or name == 'eventTalkStep22' then
                        return options.race
                    elseif name == 'eventTaklSelectCutSeane' then
                        record.shown = { select(2, ...) }
                        return options.pick
                    elseif name == 'eventTalkStep4' then
                        record.namedFor = (...)
                        return options.name
                    elseif name == 'eventTalkStepFinalAnswer' then
                        return options.final
                    end
                end,
            })
        local player =
        {
            canHireRetainer = function(_self)
                if options.canHire == nil then
                    return true
                end

                return options.canHire
            end,
            hireRetainer = function(_self, ...)
                record.hireCalls[#record.hireCalls + 1] = { ... }
                if type(options.hire) == 'function' then
                    return options.hire(...)
                end

                return options.hire
            end,
            endEvent = function() record.ended = true end,
        }
        entity.onEventStarted(player, { getActorClassId = function() return options.manager.class end }, 'talk')
        return record
    end

    local function called(record, name)
        for _, called_name in ipairs(record.clientCalls) do
            if called_name == name then return true end
        end

        return false
    end

    local function saved()
        return { applied = true, error = '', outcome = 'saved', retainerId = 9 }
    end

    it('hires the previewed candidate with the typed name through one native call', function()
        for _, manager in ipairs(managerClasses) do
            local record = runManager(
                { manager = manager, intro = 1, race = 3, pick = 2, name = 'Mira', final = 1, hire = saved() })
            assert(#record.hireCalls == 1, 'a confirmed hire should make exactly one native call')
            local call = record.hireCalls[1]
            assert(call[1] == manager.class, 'the native call should carry the manager class')
            assert(call[2] == record.namedFor, 'the native call should carry the candidate that was named')
            assert(record.shown[2] == call[2], 'the hired candidate should be the one previewed at the chosen position')
            local firstOfRace = manager.first + 5 * (3 - 1)
            assert(call[2] >= firstOfRace and call[2] <= firstOfRace + 4,
                'the candidate should come from the chosen race group of the manager city')
            assert(call[3] == 'Mira', 'the native call should carry the typed name')
            assert(called(record, 'eventTalkStepFinish') and not called(record, 'eventTalkStepBreak'),
                'a saved hire should play the finish step')
            assert(record.ended, 'the event should end')
        end
    end)

    it('refuses at the retainer cap before the dialog opens', function()
        for _, manager in ipairs(managerClasses) do
            local record = runManager({ manager = manager, canHire = false, intro = 1, race = 3, pick = 2, name = 'Mira', final = 1, hire = saved() })
            assert(#record.clientCalls == 1 and record.clientCalls[1] == 'eventTalkStepError',
                'only the error step should be played at the cap')
            assert(#record.errorArgs == 1 and record.errorArgs[1] == 1, 'the error step should carry mode 1')
            assert(not called(record, 'newEventTalkStep1'), 'the intro should not open at the cap')
            assert(#record.hireCalls == 0, 'no native hire should be attempted at the cap')
            assert(record.ended, 'the event should end')
        end
    end)

    it('hires a random candidate of the manager city when no race is chosen', function()
        for _, manager in ipairs(managerClasses) do
            local record = runManager(
                { manager = manager, intro = 1, race = 0, name = 'Mira', final = 1, hire = saved() })
            assert(#record.hireCalls == 1, 'a confirmed random hire should make exactly one native call')
            local candidate = record.hireCalls[1][2]
            assert(candidate >= manager.first and candidate <= manager.first + 74,
                'a random candidate should stay inside the manager city range')
            assert(candidate == record.namedFor, 'the random candidate should be the one that was named')
        end
    end)

    it('does not call the native hire when the player cancels at any step', function()
        local ursulie = managerClasses[1]
        local cases =
        {
            { 'declines at the intro',                 { intro = 0 } },
            { 'closes the race screen',                { intro = 1, race = -1 } },
            { 'cancels the preview',                   { intro = 1, race = 3, pick = -1 } },
            { 'closes the name widget',                { intro = 1, race = 3, pick = 2, name = '' } },
            { 'cancels the name widget with a number', { intro = 1, race = 3, pick = 2, name = -3 } },
            { 'receives no name',                      { intro = 1, race = 3, pick = 2, name = nil } },
            { 'refuses the final answer',              { intro = 1, race = 3, pick = 2, name = 'Mira', final = 2 } },
            { 'cancels the random name',               { intro = 1, race = 0, name = -3 } },
            { 'refuses the random final answer',       { intro = 1, race = 0, name = 'Mira', final = 2 } },
        }
        for _, case in ipairs(cases) do
            local options = case[2]
            options.manager = ursulie
            options.hire = saved()
            local record = runManager(options)
            assert(#record.hireCalls == 0, 'the player who ' .. case[1] .. ' must not reach the native hire')
            assert(not called(record, 'eventTalkStepFinish'), 'the player who ' .. case[1] .. ' must not see a finished hire')
            assert(record.ended, 'the event should still end after the player ' .. case[1])
        end
    end)

    it('plays the break step when the native hire is refused or gives no answer', function()
        local ursulie = managerClasses[1]
        local answers =
        {
            { applied = false, error = 'limit_reached',     outcome = 'not_saved' },
            { applied = false, error = 'name_taken',        outcome = 'not_saved' },
            { applied = false, error = 'repository_failed', outcome = 'unknown' },
            {},
            'applied',
        }
        for _, answer in ipairs(answers) do
            local record = runManager(
                { manager = ursulie, intro = 1, race = 0, name = 'Mira', final = 1, hire = answer })
            assert(#record.hireCalls == 1, 'a refused hire should still have made one native call')
            assert(called(record, 'eventTalkStepBreak') and not called(record, 'eventTalkStepFinish'),
                'a refused hire should play the break step, not the finish step')
            assert(record.ended, 'the event should end after a refused hire')
        end

        local record = runManager({ manager = ursulie, intro = 1, race = 0, name = 'Mira', final = 1, hire = nil })
        assert(called(record, 'eventTalkStepBreak') and not called(record, 'eventTalkStepFinish'),
            'a missing native answer should play the break step')
    end)

    -- Runs the retainer menu. choices is the list of menu answers in order.
    local function runRetainerMenu(choices, released)
        local record = { menuCalls = 0, releaseCalls = 0, despawns = 0, ended = false }
        local entity = loadScript('scripts/actor_templates/retainer/OrdinaryRetainer.lua',
            {
                bahamut = { retainer = {} },
                callClientFunction = function(_player, name)
                    if name == 'eventTalkRetainerMenu' then
                        record.menuCalls = record.menuCalls + 1
                        return choices[record.menuCalls] or 0
                    end
                end,
            })
        local player =
        {
            releaseRetainer = function()
                record.releaseCalls = record.releaseCalls + 1
                return released
            end,
            despawnRetainer = function() record.despawns = record.despawns + 1 end,
            endEvent = function() record.ended = true end,
        }
        entity.onEventStarted(player, {}, 'talk')
        return record
    end

    it('releases through one native call and despawns after it applies', function()
        local record = runRetainerMenu({ 3, 1 }, { applied = true, error = '', outcome = 'saved' })
        assert(record.releaseCalls == 1, 'menu choice 3 should make exactly one native release call')
        assert(record.despawns == 1, 'an applied release should despawn the retainer')
        assert(record.menuCalls == 1, 'an applied release should end the menu loop')
        assert(record.ended, 'the event should end after a release')
    end)

    it('keeps the retainer when the native release is refused or unknown', function()
        local answers =
        {
            { applied = false, error = 'not_empty',         outcome = 'not_saved' },
            { applied = false, error = 'repository_failed', outcome = 'unknown' },
            {},
        }
        for _, answer in ipairs(answers) do
            local record = runRetainerMenu({ 3, 0 }, answer)
            assert(record.releaseCalls == 1, 'a refused release should still have made one native call')
            assert(record.despawns == 0, 'a refused release must not despawn the retainer')
            assert(record.menuCalls == 2, 'a refused release should return to the retainer menu')
            assert(record.ended, 'the event should end when the menu closes')
        end
    end)

    it('returns the retainer to the bell on choice 5 without any write', function()
        local record = runRetainerMenu({ 5, 0 }, { applied = true })
        assert(record.releaseCalls == 0, 'returning to the bell must not release the retainer')
        assert(record.despawns == 1, 'returning to the bell should despawn the retainer')
        assert(record.ended, 'the event should end')
    end)

    local function runBellRelease(released)
        local record = { menus = 0, releases = 0, despawns = 0, ended = 0 }
        local entity = loadScript('scripts/actor_templates/object/RetainerFurniture.lua',
            {
                bahamut = { retainer = {} },
                callClientFunction = function(_player, name)
                    if name == 'eventPushStepOpenRetainerMenu' then return 1 end

                    if name == 'eventTalkRetainerMenu' then
                        record.menus = record.menus + 1
                        return record.menus == 1 and 3 or 0
                    end
                end,
            })
        entity.onEventStarted(
            {
                spawnRetainer = function() return {} end,
                releaseRetainer = function()
                    record.releases = record.releases + 1
                    return released
                end,
                despawnRetainer = function() record.despawns = record.despawns + 1 end,
                endEvent = function() record.ended = record.ended + 1 end,
            }, {}, 'talk')
        return record
    end

    it('releases the bell retainer and closes only after an applied result', function()
        local record = runBellRelease({ applied = true })
        assert(record.releases == 1 and record.menus == 1 and record.despawns == 1 and record.ended == 1,
            'an applied bell release must leave the menu and run one cleanup')
    end)

    it('keeps the bell menu open after a refused or missing release result', function()
        for _, result in ipairs(
            {
                { applied = false, error = 'not_empty' },
                { applied = false, error = 'repository_failed' },
                {}, false,
            }) do
            local record = runBellRelease(result)
            assert(record.releases == 1 and record.menus == 2 and record.despawns == 1 and record.ended == 1,
                'a refused bell release must return to the menu before normal exit cleanup')
        end

        local record = runBellRelease(nil)
        assert(record.releases == 1 and record.menus == 2 and record.despawns == 1 and record.ended == 1,
            'a missing bell release result must return to the menu before normal exit cleanup')
    end)
end)
