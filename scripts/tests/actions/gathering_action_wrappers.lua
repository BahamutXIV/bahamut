-----------------------------------
-- Spec: Gathering Action Wrappers
-----------------------------------

describe('gathering action wrappers', function()
    local actionNames =
    {
        'gatherers_grace',
        'gathering_eluder',
        'gathering_expert',
        'gathering_favor',
        'gathering_primary',
        'gathering_remainder',
        'gathering_resolve',
        'gathering_search',
        'gathering_secondary',
        'gathering_sense',
        'gathering_stealth',
        'gathering_success',
        'gathering_truth',
        'gathering_ward',
        'wrist_flick',
    }

    local function loadAction(name, calls, dispatches)
        local env =
        {
            bahamut =
            {
                actions =
                {
                    runGathering = function(commandObject, source, target, command)
                        table.insert(dispatches,
                            {
                                commandObject = commandObject,
                                source = source,
                                target = target,
                                command = command,
                            })
                        return 'dispatched'
                    end,
                },
                gathering =
                {
                    useAbility = function(caster, target, skill, action, container)
                        table.insert(calls,
                            {
                                caster = caster,
                                target = target,
                                skill = skill,
                                action = action,
                                container = container,
                            })
                    end,
                },
            },
        }
        local path = 'scripts/actions/gathering/' .. name .. '.lua'
        local chunk, err = loadfile(path)
        assert(chunk, 'failed to load ' .. path .. ': ' .. tostring(err))
        setfenv(chunk, env)
        return chunk()
    end

    it('delegates each registered ability to the DOL helper', function()
        local caster = {}
        local target = {}
        local skill = { id = 29801 }
        local action = {}
        local container = {}
        local command = {}
        for _, name in ipairs(actionNames) do
            local calls = {}
            local dispatches = {}
            local module = loadAction(name, calls, dispatches)

            module.onUseAbility(caster, target, skill, action, container)
            assert(#calls == 1, name .. ' should delegate once')
            assert(calls[1].caster == caster and calls[1].target == target and
                calls[1].skill == skill and calls[1].action == action and
                calls[1].container == container,
                name .. ' should preserve all action arguments')

            assert(module.onGatheringAction(caster, target, command) == 'dispatched',
                name .. ' should enter the shared battle action runner')
            assert(#dispatches == 1 and dispatches[1].commandObject == module and
                dispatches[1].source == caster and dispatches[1].target == target and
                dispatches[1].command == command,
                name .. ' should preserve the dispatch arguments')
        end
    end)

    it('applies the real DOL status and toggles a stealth stance off', function()
        local env = { _G = nil }
        env._G = env
        for _, name in ipairs(
            { 'ipairs', 'pairs', 'type', 'tonumber', 'tostring',
                'pcall', 'string', 'math',
            }) do
            env[name] = _G[name]
        end

        env.bahamut = { messageType = { SYSTEM = 0 } }
        local commands = assert(loadfile('scripts/enum/action.lua'))
        setfenv(commands, env)
        commands()
        local effects = assert(loadfile('scripts/enum/status_effect.lua'))
        setfenv(effects, env)
        effects()
        local chunk = assert(loadfile('scripts/globals/gathering.lua'))
        setfenv(chunk, env)
        chunk()

        local applied = {}
        local action =
        {
            tryStatus = function(caster, target, params, container, enabled)
                applied[#applied + 1] = { caster, target, params, container, enabled }
            end,
        }
        local caster = { statusEffects = {} }
        local skill = { id = 29705, statusId = 230100, statusDuration = 60, statusChance = 1.0 }
        local container = {}
        env.bahamut.gathering.useAbility(
            caster, nil, skill, action, container)
        assert(skill.statusId == 230100 and skill.statusDuration == 60 and
            skill.statusMagnitude == 15 and skill.statusChance == 1.0,
            'gathering success should project its configured status')
        assert(#applied == 1 and applied[1][1] == caster and
            applied[1][2] == caster and applied[1][4] == container,
            'the real helper should apply status to the caster')

        local stealth = { id = 29873, statusId = 223201, statusDuration = 4294967295, statusChance = 1.0 }
        env.bahamut.gathering.useAbility(
            caster, nil, stealth, action, container)
        assert(stealth.statusId == 223201 and stealth.statusMagnitude == 70 and
            #applied == 2,
            'stealth should store its 0.70 movement multiplier as an integer percent')

        local removed = {}
        caster.statusEffects =
        {
            hasStatusEffect = function(id) return id == 223201 end,
            getStatusEffect = function() return { tier = 1, magnitude = 70 } end,
            removeStatusEffect = function(id) removed[#removed + 1] = id end,
        }
        stealth = { id = 29873, statusId = 223201, statusDuration = 4294967295, statusChance = 1.0 }
        env.bahamut.gathering.useAbility(
            caster, nil, stealth, action, container)
        assert(removed[1] == 223201 and stealth.statusId == 0 and #applied == 2,
            'repeating the same stealth tier should remove it without reapplying')

        local hints = {}
        caster.statusEffects = {}
        caster.findNearestGatheringPoint = function() return true end
        caster.showGatheringPointHint = function(_, kind)
            hints[#hints + 1] = kind
            return { found = false }
        end
        caster.showFishingAreaHint = function(_, mode)
            hints[#hints + 1] = mode
            return { found = false }
        end
        caster.sendMessage = function() end
        for _, id in ipairs({ 29727, 29728, 29729 }) do
            env.bahamut.gathering.useAbility(
                caster, nil, { id = id }, action, container)
        end

        assert(hints[1] == 'mining' and hints[2] == 'logging' and
            hints[3] == 'fishing',
            'Truth hints should route to land and fishing catalog types')
    end)
end)
