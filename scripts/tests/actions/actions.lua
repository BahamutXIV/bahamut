-----------------------------------
-- Spec: Actions Runtime
-- Unit coverage for scripts/globals/actions.lua with mocked
-- handles: hook order, params seeding, hit/miss rolls, enmity, status
-- attempts, Prepare aborts, server combo state, and containers.
-----------------------------------

dofile('scripts/tests/helpers/expected_stats.lua')
local actionOwners = dofile('scripts/tests/helpers/action_owners.lua')

describe('action globals', function()
    local NPC_FLOOR = 0x40000000

    it('removes a later song when earlier statuses are absent', function()
        local removed
        local song = { getSource = function() return 0x100 end }
        local target =
        {
            statusEffects =
            {
                getStatusEffect = function(statusId)
                    if statusId == 3 then return song end
                end,
                removeStatusEffect = function(effect) removed = effect end,
            },
        }
        local archer = dofile('scripts/globals/class_utils/archer.lua')

        archer.removePriorSong({ actorId = 0x100 }, target, { 1, 2, 3 })

        assert(removed == song, 'later active song should be removed')
    end)

    local function makeMockMath(queue)
        local mockMath = {}
        for name, value in pairs(math) do
            mockMath[name] = value
        end

        local callIndex = 0
        mockMath.random = function()
            callIndex = callIndex + 1
            local value = queue[callIndex]
            assert(value ~= nil,
                'mock math.random exhausted at call ' .. tostring(callIndex))
            return value
        end
        return mockMath
    end

    local function loadActions(queue)
        local env = { math = makeMockMath(queue), bahamut = {} }
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'print', 'assert', 'pcall',
                'setmetatable', 'getmetatable', 'unpack', 'loadfile',
            }) do
            env[name] = _G[name]
        end

        env._G = env
        env.bit = bit
        env.dofile = function(path)
            local child, childErr = loadfile(path)
            assert(child, 'failed to load ' .. path .. ': ' .. tostring(childErr))
            setfenv(child, env)
            return child()
        end
        -- The combat files require their shared helpers; load them into this env.
        env.require = function(name)
            return env.dofile('scripts/' .. name .. '.lua')
        end
        env.dofile('scripts/utils/utils.lua')
        env.dofile('scripts/enum/action.lua')
        env.dofile('scripts/enum/class_name.lua')
        env.dofile('scripts/enum/trait.lua')
        env.dofile('scripts/enum/modifier.lua')
        env.dofile('scripts/enum/status_effect.lua')
        env.dofile('scripts/enum/element.lua')
        env.dofile('scripts/enum/equipment.lua')
        env.dofile('scripts/enum/game_message.lua')
        env.dofile('scripts/enum/item.lua')
        env.dofile('scripts/enum/aoe.lua')
        env.dofile('scripts/enum/hit.lua')
        -- The magic stat ratio reads the host's expected-stats binding.
        env.bahamut.stats = { expectedForLevel = bahamut.test.expectedStats }
        for _, combatPath in ipairs(
            {
                'scripts/combat/physical_hit_rate.lua',
                'scripts/combat/physical_damage.lua',
                'scripts/combat/critical_hit_rate.lua',
                'scripts/combat/parry_block.lua',
                'scripts/combat/magic_hit_rate.lua',
                'scripts/combat/magic_damage.lua',
            }) do
            env.dofile(combatPath)
        end

        return actionOwners.load(env.dofile), env
    end

    local function loadCommand(env, path)
        -- Production loads the enum catalog before command modules.
        if env.bahamut.statusEffect == nil then
            env.dofile('scripts/enum/status_effect.lua')
        end

        local commandChunk, commandErr = loadfile(path)
        assert(commandChunk,
            'failed to load ' .. path .. ': ' .. tostring(commandErr))
        setfenv(commandChunk, env)
        return commandChunk()
    end

    local function makeSource(overrides)
        local calls = {}
        local source =
        {
            actorId = 0x100,
            pushActionResult = function(_self, targetActorId, amount)
                table.insert(calls, { 'push', targetActorId, amount })
            end,
            hasTrait = function(_traitId)
                return false
            end,
            getMod = function(_modId)
                return 0
            end,
            getClass = function()
                return 2
            end,
            getLevel = function()
                return 10
            end,
            addMP = function(_self, amount)
                table.insert(calls, { 'addmp', amount })
            end,
            addHP = function(_self, amount)
                table.insert(calls, { 'addhp', amount })
            end,
        }
        if overrides ~= nil then
            for key, value in pairs(overrides) do
                source[key] = value
            end
        end

        return source, calls
    end

    local function makeTarget(actorId, overrides)
        local calls = {}
        local target =
        {
            actorId = actorId or (NPC_FLOOR + 1),
            enmityContainer =
            {
                addBaseEnmity = function(ownerId, casterId, amount)
                    table.insert(calls, { 'enmity', ownerId, casterId, amount })
                end,
            },
            statusEffects =
            {
                addStatusEffect = function(...)
                    table.insert(calls, { 'addstatus', ... })
                end,
                getStatusEffect = function(...)
                    return nil
                end,
                hasStatusEffect = function(...)
                    return false
                end,
                hasStatusEffectByFlag = function(...)
                    return false
                end,
                getRandomEffectByFlag = function(...)
                    return nil
                end,
                removeStatusEffect = function(...)
                    table.insert(calls, { 'removestatus', ... })
                end,
            },
            getMod = function(_modId)
                return 0
            end,
        }
        if overrides ~= nil then
            for key, value in pairs(overrides) do
                target[key] = value
            end
        end

        return target, calls
    end

    local function makeCommand(overrides)
        local command =
        {
            sourceActorId = 0x100,
            targetActorId = NPC_FLOOR + 1,
            commandType = 4,
            commandId = 27197,
            sourceAccuracy = 100,
            targetEvasion = 100,
            targetDefense = 0,
            targetVitality = 0,
            sourceCritRating = 0,
            targetCritEvasion = 0,
            sourceCritPower = 0,
            targetCritResilience = 0,
            sourceLevel = 1,
            targetLevel = 1,
            basePotency = 100,
            tpCost = 0,
            mpCost = 0,
            castTimeMs = 0,
            recastTimeMs = 0,
            statusId = 0,
            statusDuration = 0,
            statusChance = 0,
            accuracyModifier = 0,
            aoeType = 0,
            aoeRange = 0,
            aoeTarget = 0,
            comboStep = 0,
            comboId1 = 0,
            comboId2 = 0,
        }
        if overrides ~= nil then
            for key, value in pairs(overrides) do
                command[key] = value
            end
        end

        return command
    end

    it('adjusts hostile status chance for potency, MEVA, level and the enfeeble cap', function()
        local function lands(options)
            local actions, env = loadActions({ options.roll })
            env.bahamut.combat.magicHitRate.rollResist = function() return 0 end
            local source = makeSource(
                {
                    actorId = options.mob and NPC_FLOOR + 1 or 0x100,
                    getMod = function(id) return id == 26 and (options.potency or 0) or 0 end,
                })
            local target, calls = makeTarget(options.mob and 0x200 or NPC_FLOOR + 2,
                { getMod = function(id) return id == 80 and (options.sleepResist or 0) or 0 end })
            local expected = env.bahamut.stats.expectedForLevel(23, options.targetLevel or 50)
            local leaf =
            {
                onSpellCast = function(caster, victim, params, action, container)
                    if not options.rider then action.doActionNoDamage(caster, victim, params, container) end

                    action.tryStatus(caster, victim, params, container, true)
                end,
            }
            actions.run(leaf, source, target, makeCommand(
                {
                    commandType = 3,
                    commandId = options.sleep and 27306 or 27355,
                    statusId = 228001,
                    statusChance = options.chance or 0.5,
                    sourceClassId = 23,
                    targetClassId = 23,
                    sourceLevel = 50,
                    targetLevel = options.targetLevel or 50,
                    sourceMagicAccuracy = env.bahamut.stats.expectedForLevel(23, 50).magic +
                        env.bahamut.stats.expectedForLevel(23, 50).mind / 4 + (options.macc or 0),
                    targetMagicEvasion = expected.magic + expected.piety / 4 + (options.meva or 0),
                }))
            return #calls > 0
        end
        assert(not lands({ sleep = true, chance = 0.9, roll = 0.80 }), 'pure Sleep caps at 0.75')
        assert(lands({ potency = 100, roll = 0.60 }), '0.5 * (1 + 0.004 * 100) = 0.7')
        assert(not lands({ mob = true, meva = 100, roll = 0.40 }), '0.5 * (1 - 0.004 * 100) = 0.3')
        assert(not lands({ targetLevel = 55, roll = 0.40 }), '0.5 - 0.03 * 5 = 0.35')
        assert(lands({ sleep = true, macc = 100, potency = -1000, roll = 0.60 }), 'Sleep uses MACC, not potency')
        assert(not lands({ sleep = true, sleepResist = 100, roll = 0.40 }), '100 ailment resistance adds 100 MEVA')
        assert(lands({ rider = true, chance = 1, roll = 0.99 }), 'a guaranteed rider still reaches 1.0')
    end)

    it('rolls and flags Cure and Cura criticals on self and other players', function()
        for _, spell in ipairs({ { 'cure', 1000, 133 }, { 'cura', 2000, 266 } }) do
            for _, self in ipairs({ false, true }) do
                local actions, env = loadActions(self and { 0 } or { 0.5, 0 })
                local leaf = loadCommand(env, 'scripts/actions/spells/' .. spell[1] .. '.lua')
                local row
                local source = makeSource(
                    {
                        getMod = function(id) return id == 24 and 100 or 0 end,
                        pushActionResult = function(_, _, amount, crit) row = { amount, crit } end,
                    })
                actions.run(leaf, source, makeTarget(self and 0x100 or 0x200),
                    makeCommand({ commandType = 3, basePotency = spell[2], sourceLevel = 1, targetLevel = 80 }))
                assert(row[1] == spell[3] and row[2] == 1, 'floor(1.10 * 100 * magnitude/1000 * 1.21), crit flag 1')
            end
        end
    end)

    it('applies Cleric Stance to final attack spells and heals', function()
        local actions, env = loadActions({ 0.5, 0.5, 0.5 })
        local source, calls = makeSource(
            {
                getMod = function(id) return id == 24 and 100 or 0 end,
                statusEffects =
                {
                    getStatusEffect = function(id)
                        return id == env.bahamut.statusEffect.CLERIC_STANCE and {} or nil
                    end,
                },
            })
        env.bahamut.combat.magicDamage.calculate = function() return 100 end
        actions.run(loadCommand(env, 'scripts/actions/spells/stone.lua'), source, makeTarget(),
            makeCommand({ commandType = 3 }))
        assert(calls[1][3] == 120, '100 spell damage * 1.2 = 120')
        actions.run(loadCommand(env, 'scripts/actions/spells/cure.lua'), source, makeTarget(0x100),
            makeCommand({ commandType = 3, basePotency = 1000 }))
        assert(calls[2][3] == 70, 'noncritical self Cure: floor(1.10 * (100 * 0.8) * 0.8) = 70')
    end)

    it('Cleric Stance scales derived ratings for each dispatch without changing the holder', function()
        local actions, env = loadActions({ 0.5, 0.5, 0.5, 0.5, 0.5 })
        local stance = true
        local source, calls = makeSource(
            {
                getClass = function() return 23 end,
                getMod = function(id) return id == 24 and 100 or 0 end,
                statusEffects =
                {
                    getStatusEffect = function(id)
                        return stance and id == env.bahamut.statusEffect.CLERIC_STANCE and {} or nil
                    end,
                },
            })
        local attackPower
        env.bahamut.combat.magicDamage.calculate = function(_, atk)
            attackPower = atk
            return 100
        end
        actions.run(loadCommand(env, 'scripts/actions/spells/stone.lua'), source, makeTarget(),
            makeCommand(
                {
                    commandType = 3,
                    sourceLevel = 50,
                    sourceIntelligence = 200,
                    sourceAttackMagicPotency = 100,
                }))
        assert(attackPower == (240 + 200 / 4 + 100) * 1.2, 'stance scales level + INT/4 + projected AMP')
        local cure = loadCommand(env, 'scripts/actions/spells/cure.lua')
        local function cast(hmp)
            actions.run(cure, source, makeTarget(0x100),
                makeCommand({ commandType = 3, basePotency = 1000, sourceHealingMagicPotency = hmp }))
        end
        cast(100)
        assert(calls[2][3] == 73, 'CNJ Cure: floor(1.15 * (100 * 0.8) * 0.8) = 73')
        cast(200)
        assert(calls[3][3] == 147, 'updated projected HMP: floor(1.15 * (200 * 0.8) * 0.8) = 147')
        stance = false
        cast(nil)
        assert(calls[4][3] == 115 and source.getMod(24) == 100, 'removing stance leaves the holder rating unchanged')
    end)

    it('derives one Curaga pool variance and critical per cast across target dispatches', function()
        local _, env = loadActions({})
        local curaga = loadCommand(env, 'scripts/actions/spells/curaga.lua')
        local rows = {}
        local stance = false
        local source = makeSource(
            {
                getMod = function(id) return id == 24 and 1000 or 0 end,
                pushActionResult = function(_, targetId, amount, crit) rows[#rows + 1] = { amount, crit } end,
                statusEffects =
                {
                    getStatusEffect = function(id)
                        return stance and id == env.bahamut.statusEffect.CLERIC_STANCE and {} or nil
                    end,
                },
            })
        local function cast(queueTime, index, targetId)
            curaga.onBattleCommand(source, makeTarget(targetId), makeCommand(
                {
                    commandType = 3,
                    commandId = 27348,
                    queuedAt = queueTime,
                    basePotency = 3400,
                    aoeTargetHp = { 1000, 1000 },
                    aoeTargetMaxHp = { 10000, 10000 },
                    aoeTargetIndex = index,
                }))
        end
        cast(30000, 1, 0x100)
        cast(30000, 2, 0x200)
        assert(rows[1][1] == 2329 and rows[2][1] == 2329 and rows[1][2] == 1 and rows[2][2] == 1,
            'variance 1.0295396 gives pool 3850, then the critical shares are 2329')
        cast(0, 1, 0x200)
        assert(rows[3][1] == 1816 and rows[3][2] == 0, 'variance 0.9711311 gives a noncritical pool of 3632')
        stance = true
        cast(30000, 2, 0x200)
        assert(rows[4][1] == 1490 and rows[4][2] == 1, 'the varied pool applies the critical and both stance reductions')
    end)

    it('Flare falls off to half magnitude at the edge of its area', function()
        for _, row in ipairs(
            {
                { nil, 5, 2000 }, { 0, 5, 2000 }, { 2.5, 5, 1500 }, { 5, 5, 1000 },
                { 9,   5, 1000 }, { 3, 0, 2000 },
            }) do
            local actions, env = loadActions({})
            local leaf = loadCommand(env, 'scripts/actions/spells/flare.lua')
            local amount, statusMagnitude
            local onSpellCast = leaf.onSpellCast
            leaf.onSpellCast = function(caster, target, params, _, container)
                local action =
                {
                    doAction = function() end,
                    tryStatus = function() statusMagnitude = params.statusMagnitude end,
                }
                onSpellCast(caster, target, params, action, container)
                amount = action.amount
            end
            actions.run(leaf, makeSource(), makeTarget(),
                makeCommand(
                    {
                        commandType = 3,
                        commandId = 27318,
                        basePotency = 2000,
                        aoeRange = row[2],
                        aoeTargetDistance = row[1],
                    }))
            assert(amount == row[3], 'distance ' .. tostring(row[1]) .. ' gave ' .. tostring(amount))
            assert(statusMagnitude == 20, 'the damage-over-time part stays flat')
        end
    end)

    it('Thundara combo multiplies magnitude by 3.5 and halves recast', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/spells/thundara.lua')
        local params = { id = 27314, basePotency = 500, statusChance = 1, recastTimeMs = 10000 }
        leaf.onCombo({}, {}, params)
        local action = { doAction = function() end, tryStatus = function() end }
        leaf.onSpellCast({}, {}, params, action, {})
        assert(params.basePotency == 1750 and params.recastTimeMs == 5000 and params.statusChance == 0,
            '500 * 3.5 = 1750 before the spell scale, with half recast and no rider')
        assert(action.amount == 2800, '500 * 3.5 * 1.6 = 2800 combo magnitude')
    end)

    it('Burst combo scales its magnitude with the caster HP fraction', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/spells/burst.lua')
        for _, row in ipairs({ { 100, 2200 }, { 50, 3300 }, { 0, 4400 } }) do
            local params = { basePotency = 2200 }
            local caster = { getHPP = function() return row[1] end }
            leaf.onCombo(caster, {}, params)
            assert(params.basePotency == row[2], 'combo magnitude = 2200 * (2 - HP/100)')
        end

        local action = { doAction = function() end, tryStatus = function() end }
        leaf.onSpellCast({}, {}, { basePotency = 2200 }, action, {})
        assert(action.amount == 2200, 'uncomboed Burst keeps its magnitude')
    end)

    do
        local function cast(enhanced, held, magnitude)
            local actions, env = loadActions({})
            local leaf = loadCommand(env, 'scripts/actions/spells/protect.lua')
            local names = env.bahamut.statusEffect
            local removed, tried = {}, {}
            local caster = makeSource(
                {
                    hasTrait = function(traitId)
                        return enhanced and traitId == env.bahamut.trait.ENHANCED_PROTECT
                    end,
                    getMod = function() return magnitude end,
                })
            local target =
            {
                statusEffects =
                {
                    getEffects = function()
                        return held ~= nil and { held } or {}
                    end,
                    removeStatusEffect = function(id) removed[#removed + 1] = id end,
                },
            }
            local params = { statusId = names.PROTECT }
            local action =
            {
                doAction = function() end,
                tryStatus = function(_c, _t, _p, _k, enabled) tried[#tried + 1] = enabled end,
            }
            leaf.onSpellCast(caster, target, params, action, {})
            return params, removed, tried, names
        end

        it('applies Protect II only with the trait', function()
            local plain, _, _, names = cast(false, nil, 30)
            local enhanced = cast(true, nil, 30)
            assert(plain.statusId == names.PROTECT and enhanced.statusId == names.PROTECT2)
        end)

        it('replaces the other family member', function()
            local function held(id, magnitude)
                return { id = id, getMagnitude = function() return magnitude end }
            end
            local names = select(4, cast(false, nil, 0))
            local old = held(names.PROTECT, 30)
            local _, removed, tried = cast(true, old, 30)
            assert(#removed == 1 and removed[1] == names.PROTECT and tried[1] == true)
            old = held(names.PROTECT2, 10)
            _, removed, tried = cast(false, old, 30)
            assert(#removed == 1 and removed[1] == names.PROTECT2 and tried[1] == true)
            old = held(names.PROTECT, 10)
            _, removed = cast(false, old, 30)
            assert(#removed == 0, 'the same family member is left to the overwrite policy')
        end)

        it('Protect II adds defense and six resistances that its loss reverts', function()
            local _, env = loadActions({})
            local leaf = loadCommand(env, 'scripts/effects/protect2.lua')
            local mods = {}
            local owner =
            {
                addMod = function(id, value) mods[id] = (mods[id] or 0) + value end,
                subtractMod = function(id, value) mods[id] = (mods[id] or 0) - value end,
            }
            local effect = { getMagnitude = function() return 90 end }
            leaf.onGain(owner, effect, {})
            local modifier = env.bahamut.modifier
            assert(mods[modifier.DEFENSE] == 20, 'floor(90 / 4.5) defense')
            for id = modifier.FIRE_RESISTANCE, modifier.WATER_RESISTANCE do
                assert(mods[id] == 600, 'floor(6.67 * 90) resistance')
            end

            leaf.onLose(owner, effect, {})
            for id, value in pairs(mods) do
                assert(value == 0, 'modifier ' .. id .. ' should revert')
            end

            assert(mods[modifier.DEFENSE] == 0 and mods[modifier.WATER_RESISTANCE] == 0)
        end)
    end

    it('runs Prepare, Start, then Finish in order with seeded params', function()
        local actions = loadActions({})
        local order = {}
        local seen = {}
        local fake =
        {
            onWeaponSkillPrepare = function(_caster, _target, params)
                table.insert(order, 'prepare')
                seen.potency = params.basePotency
                seen.id = params.id
                return 0
            end,
            onWeaponSkillStart = function()
                table.insert(order, 'start')
                return 0
            end,
            onUseWeaponSkill = function()
                table.insert(order, 'finish')
            end,
        }
        local source = makeSource()
        local target = makeTarget()

        actions.run(fake, source, target, makeCommand({ commandId = 27197 }))

        assert(order[1] == 'prepare' and order[2] == 'start' and order[3] == 'finish',
            'expected prepare/start/finish, got ' .. table.concat(order, ','))
        assert(seen.potency == 100 and seen.id == 27197,
            'params should seed id and basePotency from the command')
    end)

    it('routes ability hooks through the Ability Prepare/Start names', function()
        local actions = loadActions({})
        local order = {}
        local fake =
        {
            onAbilityPrepare = function()
                table.insert(order, 'prepare')
                return 0
            end,
            onAbilityStart = function()
                table.insert(order, 'start')
                return 0
            end,
            onUseAbility = function()
                table.insert(order, 'finish')
            end,
        }

        actions.run(fake, makeSource(), makeTarget(), makeCommand({ commandType = 2 }))

        assert(table.concat(order, ',') == 'prepare,start,finish',
            'ability hooks should run, got ' .. table.concat(order, ','))
    end)

    it('aborts the chain when Prepare returns nonzero', function()
        local actions = loadActions({})
        local finished = false
        local fake =
        {
            onWeaponSkillPrepare = function()
                return -1
            end,
            onUseWeaponSkill = function()
                finished = true
            end,
        }
        local source, calls = makeSource()

        actions.run(fake, source, makeTarget(), makeCommand())

        assert(finished == false, 'a nonzero Prepare should skip Finish')
        assert(#calls == 0, 'an aborted command should push no rows')
    end)

    it('uses the server combo decision without shared Lua history', function()
        local actions = loadActions({})
        local comboSeen = {}
        local fake =
        {
            onWeaponSkillPrepare = function()
                return 0
            end,
            onWeaponSkillStart = function()
                return 0
            end,
            onCombo = function(_caster, _target, params)
                comboSeen.called = true
                comboSeen.isCombo = params.isCombo
            end,
            onUseWeaponSkill = function()
            end,
        }
        local source = makeSource()
        local target = makeTarget()

        actions.run(fake, source, target, makeCommand({ commandId = 555 }))
        assert(comboSeen.called == nil, 'first use should not combo')

        actions.run(fake, source, target,
            makeCommand({ commandId = 556, comboStep = 1, comboId1 = 555 }))
        assert(comboSeen.called == nil, 'Lua should not infer combos from shared history')

        actions.run(fake, source, target,
            makeCommand({ commandId = 556, isCombo = 1 }))
        assert(comboSeen.called == true and comboSeen.isCombo == true,
            'server combo state should invoke onCombo')
    end)

    it('Provoke adds 550 enmity and pushes no damage row', function()
        local actions, env = loadActions({})
        local provoke = loadCommand(env, 'scripts/actions/abilities/provoke.lua')
        local source, sourceCalls = makeSource({ getLevel = function() return 50 end })
        local target, targetCalls = makeTarget()
        local command = makeCommand({ commandType = 2, commandId = 27180 })

        actions.run(provoke, source, target, command)

        assert(#sourceCalls == 0, 'Provoke should push no action rows')
        assert(#targetCalls == 1 and targetCalls[1][1] == 'enmity',
            'Provoke should record one enmity call')
        assert(targetCalls[1][2] == target.actorId,
            'enmity owner should be the target')
        assert(targetCalls[1][3] == source.actorId,
            'enmity should point at the caster')
        assert(targetCalls[1][4] == 550,
            'Provoke enmity should be 550, got ' .. tostring(targetCalls[1][4]))
    end)

    it('fixed enmity is flat at every caster level', function()
        -- Provoke 550, Rampart 190 and Flash 380 at any level.
        local expected =
        {
            { 'provoke', 27180, 50, 550 },
            { 'provoke', 27180, 25, 550 },
            { 'provoke', 27180, 40, 550 },
            { 'flash',   27145, 50, 380 },
            { 'flash',   27145, 25, 380 },
            { 'flash',   27145, 40, 380 },
            { 'rampart', 27142, 50, 190 },
            { 'rampart', 27142, 25, 190 },
            { 'rampart', 27142, 40, 190 },
            { 'rampart', 27142, 1,  190 },
        }
        for _, row in ipairs(expected) do
            local actions, env = loadActions({})
            local module = loadCommand(env, 'scripts/actions/abilities/' .. row[1] .. '.lua')
            local source = makeSource({ getLevel = function() return row[3] end })
            local target, calls = makeTarget()
            actions.run(module, source, target, makeCommand(
                {
                    commandType = env.bahamut.commandType.ABILITY, commandId = row[2], aoeType = 0,
                }))
            local enmity
            for _, call in ipairs(calls) do
                if call[1] == 'enmity' then enmity = call[4] end
            end

            assert(enmity == row[4], row[1] .. ' at Lv' .. row[3] .. ' should add ' ..
                row[4] .. ' enmity, got ' .. tostring(enmity))
        end
    end)

    it('Rampart applies its status to the dispatched target', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/abilities/rampart.lua')
        local caster, member = { getLevel = function() return 50 end }, {}
        local statusTarget
        local action =
        {
            doAction = function() end,
            tryStatus = function(_, victim) statusTarget = victim end,
        }
        leaf.onUseAbility(caster, member, {}, action, {})
        assert(statusTarget == member, 'Rampart status should go to the dispatched member, not the caster')
    end)

    it('Aerora and combo Demolish dispel only an effect that exists', function()
        local cases =
        {
            { 'scripts/actions/spells/aerora.lua',         'onSpellCast',      {} },
            { 'scripts/actions/weaponskills/demolish.lua', 'onUseWeaponSkill', { isCombo = true } },
        }
        for _, case in ipairs(cases) do
            for _, held in ipairs({ false, true }) do
                local _, env = loadActions({})
                local leaf = loadCommand(env, case[1])
                local effect = { name = 'held' }
                local removals, lastRemoved = 0, nil
                local target =
                {
                    statusEffects =
                    {
                        getRandomEffectByFlag = function() return held and effect or nil end,
                        removeStatusEffect = function(removedEffect)
                            removals = removals + 1
                            lastRemoved = removedEffect
                        end,
                    },
                }
                local params = { basePotency = 100 }
                for key, value in pairs(case[3]) do params[key] = value end

                leaf[case[2]]({}, target, params, { doAction = function() end }, {})
                local label = case[1] .. (held and ' with' or ' without') .. ' a dispellable effect'
                assert(removals == (held and 1 or 0), label .. ' removed ' .. removals)
                assert(not held or lastRemoved == effect, label .. ' should remove that effect')
            end
        end
    end)

    it('Dragon Kick gets its weaponskill lock chance from the combo', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/weaponskills/dragon_kick.lua')
        local params = { statusChance = 0 }
        leaf.onCombo({}, {}, params)
        assert(params.statusChance == 0.50, 'combo should set the lock chance, got ' .. tostring(params.statusChance))
    end)

    it('Shroud of Saints halves the holder enmity', function()
        local actions, env = loadActions({})
        local source = makeSource(
            {
                getLevel = function() return 50 end,
                statusEffects =
                {
                    getStatusEffect = function(id)
                        if id == env.bahamut.statusEffect.SHROUD_OF_SAINTS then return {} end
                    end,
                },
            })
        local target, calls = makeTarget()
        actions.run(loadCommand(env, 'scripts/actions/abilities/flash.lua'), source, target,
            makeCommand({ commandType = 2, commandId = 27145 }))
        -- Flash is 380 at Lv50 (456 is the Sentinel figure), halved once by Shroud.
        assert(calls[1][4] == 190, 'Flash enmity 380 should halve to 190, got ' .. tostring(calls[1][4]))
    end)

    it('Blissful Mind pays out its store once through the container', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/abilities/blissful_mind.lua')
        local mp, removed = {}, 0
        local store = { getExtra = function() return 120 end }
        local caster =
        {
            actorId = 7,
            addMP = function() error('container owns the MP restore') end,
            statusEffects =
            {
                getStatusEffect = function(id)
                    if id == env.bahamut.statusEffect.BLISSFUL_MIND then return store end
                end,
                removeStatusEffect = function() removed = removed + 1 end,
            },
        }
        local container = { addMPAction = function(_, _, amount) mp[#mp + 1] = amount end }
        leaf.onUseAbility(caster, caster, {}, {}, container)
        assert(#mp == 1 and mp[1] == 120 and removed == 1, 'store should pay out once')
    end)

    it('Blissful Mind adds one whole share per tick to the running store', function()
        dofile('scripts/enum/status_effect.lua')
        local stored, replaced = 100, false
        local effectObject = dofile('scripts/effects/blissful_mind.lua')
        local effect =
        {
            -- A late tick count must not rebuild the store from the current max MP.
            tickCount = 50,
            getTier = function() return 1 end,
            getMagnitude = function() return 1000 end,
            getExtra = function() return stored end,
            setExtra = function(value) stored = value end,
        }
        local owner =
        {
            mpMax = 1000,
            statusEffects = { replaceEffect = function() replaced = true end },
        }
        effectObject.onEffectTick(owner, effect)
        assert(stored == 103, 'one tick adds floor(0.003 * 1000 + 0.25), got ' .. tostring(stored))
        owner.mpMax = 2000
        effectObject.onEffectTick(owner, effect)
        assert(stored == 109, 'the next tick adds its own share from the current max MP, got ' .. tostring(stored))
        assert(not replaced, 'below the cap nothing is replaced')
        stored = 999
        effectObject.onEffectTick(owner, effect)
        assert(replaced, 'the cap should convert to the full store')
    end)

    it('Blissful Mind accumulates at 200 max MP', function()
        local stored = 0
        local effectObject = dofile('scripts/effects/blissful_mind.lua')
        local effect =
        {
            tickCount = 0,
            getTier = function() return 1 end,
            getMagnitude = function() return 1000 end,
            getExtra = function() return stored end,
            setExtra = function(value) stored = value end,
        }
        local owner = { mpMax = 200, statusEffects = { replaceEffect = function() end } }
        -- 0.003 * 200 + 0.25 = 0.85 MP a tick: floored alone it would never store anything.
        for tick = 1, 10 do
            effect.tickCount = tick
            effectObject.onEffectTick(owner, effect)
        end

        assert(stored == 8, 'ten ticks should store floor(10 * 0.85), got ' .. tostring(stored))
    end)

    it('Rampage fades one stack a tick unless Enduring March holds', function()
        dofile('scripts/enum/status_effect.lua')
        local effectObject = dofile('scripts/effects/rampage2.lua')
        local stacks = 2
        local effect =
        {
            getExtra = function() return stacks end,
            setExtra = function(value) stacks = value end,
        }
        local marching = false
        local owner =
        {
            statusEffects =
            {
                hasStatusEffect = function(statusId)
                    return marching and statusId == bahamut.statusEffect.ENDURING_MARCH
                end,
            },
        }
        effectObject.onEffectTick(owner, effect)
        assert(stacks == 1, 'a tick should fade one stack, got ' .. tostring(stacks))
        marching = true
        effectObject.onEffectTick(owner, effect)
        assert(stacks == 1, 'Enduring March should hold the stacks')
        marching = false
        effectObject.onEffectTick(owner, effect)
        effectObject.onEffectTick(owner, effect)
        assert(stacks == 0, 'the stacks should not fade below zero, got ' .. tostring(stacks))
    end)

    it('Blissful Mind ticks each second and never sacrifices the last HP', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/abilities/blissful_mind.lua')
        local params = {}
        leaf.onAbilityStart({ hasTrait = function() return false end }, {}, params)
        assert(params.statusTick == 1, 'the store should tick once a second, got ' .. tostring(params.statusTick))

        for _, row in ipairs({ { 1000, 250 }, { 100, 99 }, { 1, 0 } }) do
            local lost, did = 0, false
            local caster =
            {
                actorId = 7,
                hp = row[1],
                hpMax = 1000,
                delHP = function(amount) lost = amount end,
                statusEffects = { getStatusEffect = function() return nil end },
            }
            local action =
            {
                doAction = function() did = true end,
                tryStatus = function() end,
            }
            local useParams = {}
            leaf.onUseAbility(caster, caster, useParams, action, {})
            assert(lost == row[2], 'HP ' .. row[1] .. ' should sacrifice ' .. row[2] .. ', got ' .. lost)
            assert(did == (row[2] > 0), 'an empty sacrifice should not store anything')
            assert(row[2] == 0 or useParams.statusMagnitude == row[2], 'the store should match the sacrifice')
        end
    end)

    it('Rampage schedules its fade on a five second tick', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/abilities/rampage.lua')
        local params = {}
        leaf.onAbilityStart({ hasTrait = function() return false end }, {}, params)
        assert(params.statusTick == 5, 'the fade should tick every 5 seconds, got ' .. tostring(params.statusTick))
    end)

    it('Excruciate ramps on a three second tick', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/abilities/excruciate.lua')
        local params = {}
        leaf.onAbilityStart({ hasTrait = function() return false end }, {}, params)
        assert(params.statusTick == 3, 'the ramp should tick every 3 seconds, got ' .. tostring(params.statusTick))
    end)

    it('Excruciate raises the heal critical chance and is spent by a critical Cure', function()
        local function cure(held)
            -- Variance roll, then the critical roll: 0.2 crits only above a 7.5 percent rate.
            local actions, env = loadActions({ 0.5, 0.2 })
            local leaf = loadCommand(env, 'scripts/actions/spells/cure.lua')
            local removed = 0
            local effect = { getTier = function() return 1 end, tickCount = 4 }
            local source = makeSource(
                {
                    statusEffects =
                    {
                        getStatusEffect = function(id)
                            if held and id == env.bahamut.statusEffect.EXCRUCIATE then return effect end
                        end,
                        removeStatusEffect = function() removed = removed + 1 end,
                    },
                })
            actions.run(leaf, source, makeTarget(0x200), makeCommand({ commandType = 3, commandId = 27346 }))
            return removed
        end

        assert(cure(false) == 0, 'without Excruciate nothing is spent')
        assert(cure(true) == 1, 'four ticks add 16 percent, so the crit lands and spends Excruciate')
    end)

    it('Quick Nock combo keeps five hits and leaves the area to the native fan-out', function()
        local _, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/weaponskills/quick_nock.lua')
        local params = { basePotency = 80, aoeType = 2, aoeTarget = 0 }
        leaf.onCombo({}, {}, params)
        assert(params.numHits == 5 and params.basePotency == 50, 'combo should be 5 hits at 0.625 potency')
        assert(params.aoeType == 2 and params.aoeTarget == 0, 'combo should not write area params')
    end)

    it('Sentinel scales Flash enmity alongside Antagonize', function()
        for _, row in ipairs(
            { { 0, 50, 456 }, { 1, 50, 684 }, { 2, 50, 752 },
                { 0, 40, 456 }, { 1, 40, 684 }, { 2, 40, 752 },
            }) do
            local actions, env = loadActions({})
            local source = makeSource(
                {
                    getLevel = function() return row[2] end,
                    statusEffects =
                    {
                        getStatusEffect = function(id)
                            if id == env.bahamut.statusEffect.SENTINEL then return {} end

                            if id == env.bahamut.statusEffect.ANTAGONIZE and row[1] > 0 then
                                return { getTier = function() return row[1] end }
                            end
                        end,
                    },
                })
            local target, calls = makeTarget()
            actions.run(loadCommand(env, 'scripts/actions/abilities/flash.lua'), source, target,
                makeCommand({ commandType = 2, commandId = 27145 }))
            assert(calls[1][4] == row[3], 'Flash: floor(380 * 1.2 * Antagonize scale), flat across levels')
        end
    end)

    it('Whirlwind pushes mitigated damage on a hit', function()
        -- hit roll, variance, crit roll (no crit at rating 0).
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local source, calls = makeSource()
        local target = makeTarget()

        actions.run(whirlwind, source, target, makeCommand())

        assert(#calls == 1 and calls[1][1] == 'push',
            'Whirlwind should push one row')
        assert(calls[1][2] == target.actorId, 'row should target the mob')
        assert(calls[1][3] == 100,
            'potency 100 with zero defense should deal 100, got ' ..
            tostring(calls[1][3]))
    end)

    it('pushes amount 0 on a miss without further rolls', function()
        -- Only the hit roll is consumed; exhaustion asserts the rest is skipped.
        local actions, env = loadActions({ 0.99 })
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local source, calls = makeSource()

        actions.run(whirlwind, source, makeTarget(), makeCommand())

        assert(#calls == 1 and calls[1][3] == 0,
            'a miss should push amount 0')
    end)

    it('does not apply a damage status after a physical miss', function()
        local actions, env = loadActions({ 0.99 })
        local chaosThrust = loadCommand(env, 'scripts/actions/weaponskills/chaos_thrust.lua')
        local source, sourceCalls = makeSource()
        local target, targetCalls = makeTarget()

        actions.run(chaosThrust, source, target, makeCommand(
            {
                commandId = 27276,
                statusId = 999,
                statusChance = 1,
            }))

        assert(#sourceCalls == 1 and sourceCalls[1][3] == 0,
            'a physical miss should push its zero-damage row')
        assert(#targetCalls == 0,
            'a status attached to a missed damage attempt should not apply')
    end)

    it('Chaos Thrust crits add 0.2 to the crit multiplier through the runner', function()
        -- hit roll, variance, crit roll (a crit at rating 0).
        local function crit(path, commandId)
            local actions, env = loadActions({ 0.10, 0.50, 0.0 })
            local leaf = loadCommand(env, path)
            local source, calls = makeSource()
            actions.run(leaf, source, makeTarget(), makeCommand({ commandId = commandId }))
            assert(#calls == 1 and calls[1][1] == 'push', 'the leaf should push one row')
            return calls[1][3]
        end

        assert(crit('scripts/actions/weaponskills/whirlwind.lua', 27197) == 121,
            'a plain crit at even level should deal 1.21x')
        assert(crit('scripts/actions/weaponskills/chaos_thrust.lua', 27276) == 141,
            'Chaos Thrust should deal 1.41x on a crit')
    end)

    it('rolls physical variance from 0.92 to 1.08 on the flat path', function()
        -- hit roll, variance, crit roll (no crit at rating 0).
        local function flat(varianceRoll)
            local actions, env = loadActions({ 0.10, varianceRoll, 99.0 })
            local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
            local source, calls = makeSource()
            actions.run(whirlwind, source, makeTarget(), makeCommand())
            return calls[1][3]
        end

        assert(flat(0.0) == 92, 'the lowest roll should deal 0.92 of 100, got ' .. tostring(flat(0.0)))
        assert(flat(0.5) == 100, 'the middle roll should deal 100')
        assert(flat(0.999999) == 108, 'the highest roll should deal 1.08 of 100')
    end)

    -- A Lv50 Dragoon with a 127 damage, 3.1 s weapon against an even-level mob
    -- with no defense: stat ratio 1 at expected attributes, level factor 1.
    local function weaponCommand(classId, level, overrides)
        local expected = bahamut.test.expectedStats(classId, level)
        local command = makeCommand(
            {
                commandType = 2,
                actionType = 1,
                sourceClassId = classId,
                sourceLevel = level,
                targetLevel = level,
                sourceStrength = expected.strength,
                sourceVitality = expected.vitality,
                sourceDexterity = expected.dexterity,
                sourceIntelligence = expected.intelligence,
                sourceMind = expected.mind,
                sourcePiety = expected.piety,
                sourceWeaponDamagePower = 127,
                sourceWeaponDelayMs = 3100,
            })
        for key, value in pairs(overrides or {}) do
            command[key] = value
        end

        return command
    end

    -- One hit with the middle variance roll and no crit; returns the pushed amount.
    local function swing(path, commandOverrides, targetOverrides)
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local leaf = loadCommand(env, path)
        local source, calls = makeSource()
        local target = makeTarget(nil, targetOverrides)
        actions.run(leaf, source, target, weaponCommand(8, 50, commandOverrides))
        assert(#calls == 1 and calls[1][1] == 'push', path .. ' should push one row')
        return calls[1][3]
    end

    it('Jump swings the weapon like an auto-attack and adds 1.2 reference weapons', function()
        local jump = swing('scripts/actions/abilities/jump.lua', { commandId = 27266 })
        assert(jump == 309, 'a Lv50 Jump should deal 207 from the swing plus 102 flat, got ' .. tostring(jump))
    end)

    it('Light Shot swings the weapon like an auto-attack', function()
        local shot = swing('scripts/actions/abilities/light_shot.lua', { commandId = 27259 })
        assert(shot == 207, 'a Lv50 Light Shot should deal the 207 auto-attack swing, got ' .. tostring(shot))
    end)

    it('Throw swings the dispatched throwing weapon and pushes one row', function()
        local function throw(damagePower)
            return swing('scripts/actions/abilities/throw.lua',
                { commandId = 22113, sourceWeaponDamagePower = damagePower, sourceWeaponDelayMs = 4000 })
        end

        local weak, strong = throw(5), throw(61)
        assert(weak > 0 and strong > weak,
            'Throw should scale with the thrown weapon, got ' .. tostring(weak) .. ' and ' .. tostring(strong))

        local actions, env = loadActions({ 0.99 })
        local module = loadCommand(env, 'scripts/actions/abilities/throw.lua')
        local source, calls = makeSource()
        actions.run(module, source, makeTarget(), weaponCommand(8, 50,
            { commandId = 22113, sourceWeaponDamagePower = 61, sourceWeaponDelayMs = 4000 }))
        assert(#calls == 1 and calls[1][3] == 0, 'a missed Throw should push one 0 row')
    end)

    it('Shoulder Tackle hits like a weaponskill at the reference potency', function()
        local hated = { enmityContainer = { addBaseEnmity = function() end } }
        local tackle = swing('scripts/actions/abilities/shoulder_tackle.lua',
            { commandId = 27108, targetHasSourceEnmity = 1 }, hated)
        assert(tackle == 503, 'a Lv50 Shoulder Tackle should deal 503, got ' .. tostring(tackle))

        -- The same weapon through a plain weaponskill at potency 100.
        local plain = swing('scripts/actions/weaponskills/whirlwind.lua',
            { commandType = 4, commandId = 27197, basePotency = 100 })
        assert(plain == tackle, 'a weaponskill at potency 100 should deal the same, got ' .. tostring(plain))
    end)

    it('keeps the flat amount for an ability with no dispatched weapon', function()
        for _, path in ipairs({ 'scripts/actions/abilities/jump.lua', 'scripts/actions/abilities/light_shot.lua' }) do
            local dealt = swing(path, { sourceWeaponDamagePower = 0 })
            assert(dealt == 100, path .. ' with no weapon should keep its flat potency, got ' .. tostring(dealt))
        end
    end)

    it('gives a broken weapon neither flat potency nor reference weapons', function()
        for _, path in ipairs({ 'scripts/actions/abilities/jump.lua', 'scripts/actions/abilities/light_shot.lua' }) do
            local dealt = swing(path, { sourceWeaponDamagePower = 0, sourceWeaponDisabled = 1 })
            assert(dealt <= 1, path .. ' with a broken weapon dealt ' .. tostring(dealt))
        end
    end)

    it('Savage Blade deals 1.076 of the base potency on a combo and not 1.25', function()
        -- A Lv27 Gladiator with a 23 damage, 2.5 s sword on a Lv30 mob.
        local function savage(isCombo)
            local actions, env = loadActions({ 0.10, 0.50, 99.0 })
            local leaf = loadCommand(env, 'scripts/actions/weaponskills/savage_blade.lua')
            local source, calls = makeSource()
            actions.run(leaf, source, makeTarget(), weaponCommand(3, 27,
                {
                    commandType = 4,
                    commandId = 27152,
                    basePotency = 105,
                    isCombo = isCombo,
                    sourceWeaponDamagePower = 23,
                    sourceWeaponDelayMs = 2500,
                    targetLevel = 30,
                    targetDefense = 136,
                    targetVitality = 108,
                }))
            return calls[1][3]
        end

        assert(savage(0) == 60, 'a Savage Blade without the combo should deal 60')
        local comboed = savage(1)
        assert(comboed == 65, 'a comboed Savage Blade should land at 65 inside the 64-66 band, got ' .. tostring(comboed))
    end)

    -- A Lv30 mob TP move on a Lv27 player with no defense: the mob weapon is
    -- (7 + level) * combat_dmg_mult at the swing delay with a stat ratio of 1.
    local function mobMove(overrides, varianceRoll, critRoll)
        local actions, env = loadActions({ 0.10, varianceRoll or 0.50, critRoll or 99.0 })
        local leaf = loadCommand(env, 'scripts/actions/mobskills/default.lua')
        local source, calls = makeSource({ isPlayer = false, actorId = NPC_FLOOR + 93 })
        local command = makeCommand(
            {
                commandType = 4,
                actionType = 1,
                commandId = 23144,
                targetActorId = 0x100,
                sourceLevel = 30,
                targetLevel = 27,
                sourceWeaponDelayMs = 4200,
            })
        for key, value in pairs(overrides or {}) do
            command[key] = value
        end

        actions.run(leaf, source, makeTarget(overrides and overrides.targetActorId or 0x100), command)
        assert(#calls == 1 and calls[1][1] == 'push', 'the mob move should push one row')
        return calls[1][3]
    end

    it('prices a mob TP move from a level weapon, the mob delay and its row potency', function()
        assert(mobMove() == 155, 'a Lv30 mob move at potency 100 should deal 155')
        assert(mobMove({ sourceWeaponDelayMs = 0 }) == 155, 'a missing delay should read 4.2 s')
        assert(mobMove({ sourceWeaponDelayMs = 3000 }) == 170, 'a 3.0 s swing delay should deal 170')
        assert(mobMove({ basePotency = 50 }) == 77, 'potency 50 should halve the move')
        assert(mobMove({ basePotency = 25 }) == 39, 'potency 25 should quarter the move')
        assert(mobMove({ sourceCombatDamageMultiplier = 0.5 }) == 77, 'combat_dmg_mult 0.5 should halve the weapon')
    end)

    it('prices a mob physical move typed as an Ability on the same weapon model as a weaponskill', function()
        local ability = 2
        assert(mobMove({ commandType = ability }) == 155, 'a Lv30 mob Ability at potency 100 should deal 155')
        assert(mobMove({ commandType = ability, sourceWeaponDelayMs = 3000 }) == 170,
            'a 3.0 s swing delay should deal 170 for an Ability')
        assert(mobMove({ commandType = ability, basePotency = 50 }) == 77, 'potency 50 should halve the Ability')
        assert(mobMove({ commandType = ability, sourceCombatDamageMultiplier = 0.5 }) == 77,
            'combat_dmg_mult 0.5 should halve the Ability weapon')
        assert(mobMove({ commandType = ability, sourceLevel = 58, targetLevel = 50 }) ==
            mobMove({ sourceLevel = 58, targetLevel = 50 }), 'the Ability should carry the level factor of a weaponskill')
        assert(mobMove({ commandType = ability, sourceLevel = 58, targetLevel = 50 }) ~= 100,
            'a Lv58 mob Ability should not read the flat amount')
        assert(mobMove({ commandType = ability, sourceAttackModifier = 40 }) == 155,
            'a mob Ability weapon model should ignore the attack modifier')
    end)

    it('keeps the flat amount for a mob Ability with no weapon data', function()
        -- No delay and no combat_dmg_mult: the flat path of amount + 0.36 ATK.
        assert(mobMove({ commandType = 2, sourceWeaponDelayMs = 0 }) == 100,
            'a mob Ability with no weapon data should keep its flat potency')
        assert(mobMove({ commandType = 2, sourceWeaponDelayMs = 0, sourceAttackModifier = 50 }) == 118,
            'the flat Ability should add 0.36 per attack modifier point')
        assert(mobMove({ commandType = 2, sourceWeaponDelayMs = 0, sourceLevel = 58, targetLevel = 50 }) == 100,
            'the flat Ability should ignore the level')
        -- A weaponskill with no weapon data still swings the 4.2 s level weapon.
        assert(mobMove({ sourceWeaponDelayMs = 0 }) == 155, 'a weaponskill with no delay should read 4.2 s')
    end)

    it('varies a mob TP move by the physical variance and ignores the attack modifier', function()
        local low, high = mobMove(nil, 0.0), mobMove(nil, 0.999999)
        assert(low == 143 and high == 167, 'a mob move should span 143-167, got ' .. low .. '-' .. high)
        assert(mobMove({ sourceAttackModifier = 40 }) == 155, 'an attack modifier should not change the mob weapon model')
    end)

    it('never crits a lower-level player from a notorious monster TP move', function()
        -- Lv58 mob on a Lv50 player; crit roll 0.0 crits whenever the rate is above 0.
        local function move(extra, actorId)
            local overrides = { sourceLevel = 58, targetLevel = 50, targetActorId = actorId or 0x100 }
            for key, value in pairs(extra) do
                overrides[key] = value
            end

            return mobMove(overrides, 0.50, 0.0)
        end

        assert(move({ sourceIsNotorious = 0 }) == 480, 'a normal Lv58 mob should crit for 480')
        local notorious = move({ sourceIsNotorious = 1 })
        assert(notorious == 331, 'a notorious Lv58 mob should not crit a Lv50 player, got ' .. tostring(notorious))
        -- Equal levels and a mob target keep the crit: both sides deal the same.
        assert(move({ sourceIsNotorious = 1, targetLevel = 58 }) == move({ sourceIsNotorious = 0, targetLevel = 58 }),
            'a notorious monster should still crit an equal-level player')
        assert(move({ sourceIsNotorious = 1 }, NPC_FLOOR + 7) == move({ sourceIsNotorious = 0 }, NPC_FLOOR + 7),
            'a notorious monster should still crit a mob target')
        local uncrit = mobMove({ sourceLevel = 58, targetLevel = 58, sourceIsNotorious = 1 }, 0.50, 99.0)
        assert(move({ sourceIsNotorious = 1, targetLevel = 58 }) > uncrit,
            'the equal-level notorious hit should carry the crit multiplier')
    end)

    it('keeps status-only actions available after an empty action attempt', function()
        local actions, env = loadActions({})
        local utility =
        {
            onUseWeaponSkill = function(caster, target, params, action, container)
                params.statusId = 999
                params.statusChance = 1
                action.doAction(caster, target, params, container)
                action.tryStatus(caster, target, params, container, true)
            end,
        }
        local rows = {}
        local source = makeSource(
            {
                pushActionResult = function(_self, ...)
                    rows[#rows + 1] = { ... }
                end,
            })
        local target, targetCalls = makeTarget()

        actions.run(utility, source, target, makeCommand())

        assert(#rows == 1, 'a status-only action should push only its status row')
        assert(rows[1][1] == target.actorId and rows[1][2] == 0,
            'the status row should name the target with no amount')
        assert(rows[1][5] == 536870912 + 999 and rows[1][6] == 30328,
            'the status row should show the status sheet id with text 30328')
        assert(#targetCalls == 1 and targetCalls[1][1] == 'addstatus',
            'a status-only action should still apply its status')
    end)

    -- A status-only leaf: doAction with no amount, then tryStatus.
    local function statusOnlyLeaf(statusId, chance)
        return
        {
            onUseAbility = function(caster, target, params, action, container)
                params.statusId = statusId
                params.statusChance = chance
                action.doAction(caster, target, params, container)
                action.tryStatus(caster, target, params, container, true)
            end,
        }
    end

    local function recordRows()
        local rows = {}
        local source = makeSource(
            {
                pushActionResult = function(_self, ...)
                    rows[#rows + 1] = { ... }
                end,
            })
        return source, rows
    end

    it('a status-only action pushes one status row for each target it reaches', function()
        local actions = loadActions({})
        local source, rows = recordRows()
        local leaf = statusOnlyLeaf(223129, 1)
        -- An area runs the leaf once per target: the caster, then a member.
        for _, actorId in ipairs({ 0x100, 0x101 }) do
            actions.run(leaf, source, makeTarget(actorId), makeCommand(
                {
                    commandType = 2,
                    commandId = 27351,
                    targetActorId = actorId,
                }))
        end

        assert(#rows == 2, 'each target should get exactly one row, got ' .. tostring(#rows))
        for index, actorId in ipairs({ 0x100, 0x101 }) do
            assert(rows[index][1] == actorId, 'row ' .. index .. ' should name its target')
            assert(rows[index][5] == 536870912 + 223129, 'row ' .. index .. ' should carry Protect')
            assert(rows[index][6] == 30328, 'row ' .. index .. ' should use text 30328')
        end
    end)

    it('a status-only action that does not land pushes no row', function()
        local actions = loadActions({})
        local source, rows = recordRows()
        local target, targetCalls = makeTarget(0x101)

        actions.run(statusOnlyLeaf(223129, 0), source, target, makeCommand({ commandType = 2 }))

        assert(#rows == 0, 'a status that never lands should show no status row')
        assert(#targetCalls == 0, 'a status that never lands should not apply')
    end)

    it('doStatusAction pushes its 30101 row once and no 30328 row', function()
        local actions = loadActions({})
        local source, rows = recordRows()
        local target = makeTarget(0x100)
        local leaf =
        {
            onUseAbility = function(caster, victim, params, action, container)
                params.statusId = 223062
                params.statusChance = 1
                action.doStatusAction(caster, victim, params, container)
            end,
        }

        actions.run(leaf, source, target, makeCommand({ commandType = 2, targetActorId = 0x100 }))

        assert(#rows == 1, 'doStatusAction should push one row, got ' .. tostring(#rows))
        assert(rows[1][5] == 536870912 + 223062 and rows[1][6] == 30101,
            'doStatusAction should keep its 30101 status row')
    end)

    -- A player source holding one status, with the removals it records.
    local function holdingSource(statusId, effect, overrides)
        local removed = {}
        local source, calls = makeSource(overrides)
        source.statusEffects =
        {
            getStatusEffect = function(id)
                if id == statusId then
                    return effect
                end
            end,
            removeStatusEffect = function(removedEffect, _container, textId)
                removed[#removed + 1] = { removedEffect, textId }
            end,
        }
        return source, calls, removed
    end

    local function heldEffect(magnitude, tier)
        return
        {
            getMagnitude = function() return magnitude end,
            getTier = function() return tier or 1 end,
        }
    end

    -- A leaf that records the params its finish hook sees.
    local function paramsProbe(seen)
        local record = function(_caster, _target, params)
            seen.numHits = params.numHits
            seen.recastTimeMs = params.recastTimeMs
            seen.enmityModifier = params.enmityModifier
        end
        return { onUseAbility = record, onUseWeaponSkill = record }
    end

    it('Barrage gives Light Shot its magnitude in hits and is spent', function()
        local actions, env = loadActions({})
        local barrage = heldEffect(3)
        local source, _, removed = holdingSource(env.bahamut.statusEffect.BARRAGE, barrage)
        local seen = {}

        actions.run(paramsProbe(seen), source, makeTarget(), makeCommand(
            {
                commandType = 2,
                commandId = 27259,
                numHits = 1,
            }))

        assert(seen.numHits == 3, 'Light Shot should take Barrage magnitude hits, got ' .. tostring(seen.numHits))
        assert(#removed == 1 and removed[1][1] == barrage and removed[1][2] == 30331,
            'Barrage should be spent with its wear-off text')
    end)

    it('Barrage leaves other commands alone and stays held', function()
        local actions, env = loadActions({})
        local source, _, removed = holdingSource(env.bahamut.statusEffect.BARRAGE, heldEffect(3))
        local seen = {}

        actions.run(paramsProbe(seen), source, makeTarget(), makeCommand(
            {
                commandType = 2,
                commandId = 27224,
                numHits = 1,
            }))

        assert(seen.numHits == 1, 'only Light Shot should take extra hits')
        assert(#removed == 0, 'Barrage should wait for Light Shot')
    end)

    it('Keen Flurry halves the next weaponskill recast, all of it at tier 2, and is spent', function()
        for _, row in ipairs({ { tier = 1, recast = 5000 }, { tier = 2, recast = 0 } }) do
            local actions, env = loadActions({})
            local flurry = heldEffect(0, row.tier)
            local source, _, removed = holdingSource(env.bahamut.statusEffect.KEEN_FLURRY, flurry)
            local seen = {}

            local override = actions.run(paramsProbe(seen), source, makeTarget(), makeCommand(
                {
                    commandType = 4,
                    recastTimeMs = 10000,
                }))

            assert(seen.recastTimeMs == row.recast, 'tier ' .. row.tier .. ' recast should be ' .. row.recast)
            assert(override == row.recast, 'tier ' .. row.tier .. ' should publish its recast')
            assert(#removed == 1 and removed[1][1] == flurry, 'Keen Flurry should be spent')
        end
    end)

    it('Keen Flurry waits for a weaponskill', function()
        local actions, env = loadActions({})
        local source, _, removed = holdingSource(env.bahamut.statusEffect.KEEN_FLURRY, heldEffect(0))
        local seen = {}

        actions.run(paramsProbe(seen), source, makeTarget(), makeCommand(
            {
                commandType = 2,
                recastTimeMs = 10000,
            }))

        assert(seen.recastTimeMs == 10000, 'an ability keeps its recast')
        assert(#removed == 0, 'Keen Flurry should stay held')
    end)

    local function useKeenFlurryLeaf(hp)
        local actions, env = loadActions({})
        local leaf = loadCommand(env, 'scripts/actions/abilities/keen_flurry.lua')
        local events = {}
        local source = makeSource(
            {
                getHP = function() return hp end,
                delHP = function(amount) events[#events + 1] = { 'delhp', amount } end,
                statusEffects =
                {
                    getStatusEffect = function() return nil end,
                    addStatusEffect = function(statusId) events[#events + 1] = { 'status', statusId } end,
                },
            })

        actions.run(leaf, source, source, makeCommand(
            {
                commandType = 2,
                commandId = 27265,
                targetActorId = 0x100,
                statusId = 223091,
                statusDuration = 30,
                statusChance = 1,
            }))

        return events
    end

    it('Keen Flurry costs a tenth of current HP on use, before its status', function()
        local events = useKeenFlurryLeaf(1005)
        assert(#events == 2, 'one HP cost and one status, got ' .. #events)
        assert(events[1][1] == 'delhp' and events[1][2] == 100, 'the cost should be floor(10 % of current HP)')
        assert(events[2][1] == 'status' and events[2][2] == 223091)
    end)

    it('Keen Flurry costs nothing below 10 HP', function()
        local events = useKeenFlurryLeaf(9)
        assert(#events == 1 and events[1][1] == 'status', '9 HP should pay nothing and keep the status')

        events = useKeenFlurryLeaf(10)
        assert(events[1][1] == 'delhp' and events[1][2] == 1, '10 HP should pay 1')
    end)

    it('the weaponskill that spends Keen Flurry costs no HP', function()
        local actions, env = loadActions({})
        local paid = 0
        local source, _, removed = holdingSource(env.bahamut.statusEffect.KEEN_FLURRY, heldEffect(0),
            {
                getHP = function() return 1000 end,
                delHP = function() paid = paid + 1 end,
            })

        actions.run(paramsProbe({}), source, makeTarget(), makeCommand({ recastTimeMs = 10000 }))

        assert(#removed == 1, 'Keen Flurry should be spent')
        assert(paid == 0, 'the HP was paid on use')
    end)

    it('Keen Flurry and Blood for Blood each cost HP once', function()
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local flurryLeaf = loadCommand(env, 'scripts/actions/abilities/keen_flurry.lua')
        local bloodLeaf = loadCommand(env, 'scripts/actions/abilities/blood_for_blood.lua')
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local held, paid = {}, {}
        local hp = 1000
        local source = makeSource(
            {
                getHP = function() return hp end,
                delHP = function(amount)
                    hp = hp - amount
                    paid[#paid + 1] = amount
                end,
                statusEffects =
                {
                    getStatusEffect = function(statusId) return held[statusId] end,
                    addStatusEffect = function(statusId) held[statusId] = heldEffect(0) end,
                    removeStatusEffect = function(effect)
                        for statusId, value in pairs(held) do
                            if value == effect then
                                held[statusId] = nil
                            end
                        end
                    end,
                },
            })

        for _, row in ipairs({ { flurryLeaf, 27265, 223091 }, { bloodLeaf, 27264, 223219 } }) do
            actions.run(row[1], source, source, makeCommand(
                {
                    commandType = 2,
                    commandId = row[2],
                    targetActorId = 0x100,
                    statusId = row[3],
                    statusDuration = 30,
                    statusChance = 1,
                }))
        end

        actions.run(whirlwind, source, makeTarget(), makeCommand({ recastTimeMs = 10000 }))

        assert(#paid == 2 and paid[1] == 100 and paid[2] == 90, 'each ability should charge once')
        assert(next(held) == nil, 'the weaponskill should spend both')
    end)

    -- Whirlwind at potency 100 and zero defense deals 100 without Blood for Blood.
    local function bloodForBloodSwing(tier, aoeTargetIndex)
        -- hit roll, variance, crit roll (no crit at rating 0).
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local blood = heldEffect(0, tier)
        local paid = {}
        local source, calls, removed = holdingSource(env.bahamut.statusEffect.BLOOD_FOR_BLOOD, blood,
            {
                getHP = function() return 1005 end,
                delHP = function(amount) paid[#paid + 1] = amount end,
            })

        actions.run(whirlwind, source, makeTarget(), makeCommand({ aoeTargetIndex = aoeTargetIndex }))

        assert(#calls == 1 and calls[1][1] == 'push', 'Whirlwind should push one row')
        return calls[1][3], paid, removed, blood
    end

    it('Blood for Blood strengthens the next weaponskill for a tenth of current HP and is spent', function()
        local amount, paid, removed, blood = bloodForBloodSwing(1, 1)
        assert(amount == 110, 'tier 1 should deal 1.10x, got ' .. tostring(amount))
        assert(#paid == 1 and paid[1] == 100, 'the holder should pay floor(10 % of current HP)')
        assert(#removed == 1 and removed[1][1] == blood, 'Blood for Blood should be spent')

        local enhanced = bloodForBloodSwing(2, 1)
        assert(enhanced > amount, 'tier 2 should hit harder than tier 1, got ' .. tostring(enhanced))
    end)

    it('Blood for Blood is paid once across an area weaponskill', function()
        local amount, paid, removed = bloodForBloodSwing(1, 2)
        assert(amount == 110, 'a later area target should still take the scale')
        assert(#paid == 0, 'only the first area target should pay HP')
        assert(#removed == 0, 'only the first area target should spend the status')
    end)

    -- A player holding Quelling Strike. Whirlwind rows record the enmity
    -- modifier they ship with.
    local function quellingHolder(env)
        local enmity = {}
        local source, _, removed = holdingSource(env.bahamut.statusEffect.QUELLING_STRIKE, heldEffect(300),
            { pushActionResult = function(_, _, _, _, _, enmityModifier) enmity[#enmity + 1] = enmityModifier end })
        return source, enmity, removed
    end

    it('Quelling Strike scales a weaponskill by 0.8 and leaves the status to the native flow', function()
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local source, enmity, removed = quellingHolder(env)

        actions.run(whirlwind, source, makeTarget(), makeCommand())

        assert(#enmity == 1 and math.abs(enmity[1] - 0.8) < 1e-9, 'the weaponskill should scale enmity by 0.8')
        assert(#removed == 0, 'the native flow ends the status')
    end)

    it('Quelling Strike leaves a spell or an ability unscaled', function()
        for _, commandType in ipairs({ 2, 3 }) do
            local actions, env = loadActions({})
            local source, _, removed = quellingHolder(env)
            local seen = {}
            local probe = paramsProbe(seen)
            probe.onSpellCast = probe.onUseAbility

            actions.run(probe, source, makeTarget(), makeCommand({ commandType = commandType }))

            assert(seen.enmityModifier == nil, 'command type ' .. commandType .. ' should keep its enmity')
            assert(#removed == 0)
        end
    end)

    it('held command buffs leave a mob source alone', function()
        local actions, env = loadActions({})
        local source, _, removed = holdingSource(env.bahamut.statusEffect.QUELLING_STRIKE, heldEffect(0),
            { actorId = NPC_FLOOR + 5 })
        local seen = {}

        actions.run(paramsProbe(seen), source, makeTarget(0x100), makeCommand({ commandType = 4 }))

        assert(seen.enmityModifier == nil, 'a mob holder should not change its enmity')
        assert(#removed == 0)
    end)

    -- A player holding Power Surge. The harness replays the engine's order for
    -- a replacement: the old stage's loss hook, a new row at count zero, then
    -- the new stage's gain hook. Modifiers start at zero, so a leak shows.
    local function surgeHolder(withTrait)
        local actions, env = loadActions({})
        local names = env.bahamut
        local ids =
        {
            names.statusEffect.POWER_SURGE_I,
            names.statusEffect.POWER_SURGE_II,
            names.statusEffect.POWER_SURGE_III,
        }
        local leaves = {}
        for index, file in ipairs({ 'power_surge_i', 'power_surge_ii', 'power_surge_iii' }) do
            leaves[ids[index]] = loadCommand(env, 'scripts/effects/' .. file .. '.lua')
        end

        local holder = { ids = ids, mods = {}, replacements = 0, applied = 0 }
        local function whole(value)
            assert(value == math.floor(value), 'amounts must be whole, got ' .. tostring(value))
            return value
        end

        local function newEffect(id, tier, magnitude, duration)
            local effect = { id = id, tier = tier, magnitude = whole(magnitude), duration = duration, extra = 0, refreshes = 0 }
            function effect.getTier() return effect.tier end
            function effect.getMagnitude() return effect.magnitude end
            function effect.getExtra() return effect.extra end
            function effect.setExtra(value) effect.extra = whole(value) end
            function effect.setDuration(value) effect.duration = value end
            function effect.refreshTime()
                effect.refreshes = effect.refreshes + 1
                effect.durationAtRefresh = effect.duration
            end
            return effect
        end

        local source
        source = makeSource(
            {
                hasTrait = function(traitId)
                    return withTrait and traitId == names.trait.ENHANCED_POWER_SURGE
                end,
                addMod = function(id, value)
                    holder.mods[id] = (holder.mods[id] or 0) + whole(value)
                end,
                subtractMod = function(id, value)
                    holder.mods[id] = (holder.mods[id] or 0) - whole(value)
                end,
                statusEffects =
                {
                    getStatusEffect = function(id)
                        if holder.held ~= nil and holder.held.id == id then
                            return holder.held
                        end
                    end,
                    replaceEffect = function(old, id, tier, magnitude, duration)
                        assert(old == holder.held, 'only the held stage is replaced')
                        leaves[old.id].onLose(source, old)
                        holder.held = newEffect(id, tier, magnitude, duration)
                        holder.replacements = holder.replacements + 1
                        leaves[id].onGain(source, holder.held)
                    end,
                    removeStatusEffect = function(effect)
                        -- The ability clears Life Surge by id, which is never held here.
                        if type(effect) == 'table' then
                            assert(effect == holder.held, 'only the held stage is removed')
                            leaves[effect.id].onLose(source, effect)
                            holder.held = nil
                        end
                    end,
                },
            })

        function holder.attack() return holder.mods[names.modifier.ATTACK] or 0 end
        function holder.defense() return holder.mods[names.modifier.DEFENSE] or 0 end

        -- The ability leaf as the command flow runs it, with the status row's 60 s.
        function holder.useAbility()
            local ability = loadCommand(env, 'scripts/actions/abilities/power_surge.lua')
            local params = { id = names.action.POWER_SURGE, statusId = ids[1], statusDuration = 60 }
            local action =
            {
                doAction = function() end,
                tryStatus = function(caster, _target, statusParams)
                    holder.held = newEffect(statusParams.statusId, statusParams.statusTier or 0,
                        statusParams.statusMagnitude or 0, statusParams.statusDuration)
                    holder.applied = holder.applied + 1
                    leaves[statusParams.statusId].onGain(caster, holder.held)
                end,
            }
            ability.onAbilityStart(source, makeTarget(), params)
            ability.onUseAbility(source, makeTarget(), params, action, nil)
        end

        -- kind: 'weaponskill', 'jump', 'ability' or 'spell'.
        function holder.act(kind, count, overrides)
            for _ = 1, count or 1 do
                local command = { commandType = 4 }
                if kind == 'jump' then
                    command = { commandType = 2, commandId = names.action.JUMP }
                elseif kind == 'ability' then
                    command = { commandType = 2, commandId = 27224 }
                elseif kind == 'spell' then
                    command = { commandType = 3, commandId = 27355 }
                end

                for key, value in pairs(overrides or {}) do
                    command[key] = value
                end

                actions.run(paramsProbe({}), source, makeTarget(), makeCommand(command))
            end
        end

        return holder
    end

    -- The stage held, and the modifiers it should leave on the holder.
    local function assertSurgeStage(holder, stage, attack, label)
        assert(holder.held ~= nil and holder.held.id == holder.ids[stage],
            label .. ': Power Surge stage ' .. stage .. ' should be held')
        assert(holder.attack() == attack, label .. ': attack should be ' .. attack .. ', got ' .. holder.attack())
        assert(holder.defense() == -158, label .. ': defense should be -158, got ' .. holder.defense())
        assert(holder.held.duration == 60, label .. ': the stage should last 60 s')
    end

    it('Power Surge gives each stage its attack bonus and the same defense penalty', function()
        for _, row in ipairs({ { trait = false, attack = { 115, 231, 346 } }, { trait = true, attack = { 126, 254, 380 } } }) do
            local label = row.trait and 'with the trait' or 'without the trait'
            local holder = surgeHolder(row.trait)
            holder.useAbility()
            assertSurgeStage(holder, 1, row.attack[1], label .. ' stage I')
            holder.act('weaponskill', 4)
            assertSurgeStage(holder, 2, row.attack[2], label .. ' stage II')
            holder.act('jump', 10)
            assertSurgeStage(holder, 3, row.attack[3], label .. ' stage III')
            assert(holder.applied == 1 and holder.replacements == 2, label .. ': one application, two replacements')
        end
    end)

    it('Power Surge refreshes on a weaponskill and on Jump', function()
        local holder = surgeHolder(false)
        holder.useAbility()
        holder.act('weaponskill')
        assert(holder.held.refreshes == 1, 'a weaponskill should refresh Power Surge')
        holder.act('jump')
        assert(holder.held.refreshes == 2, 'Jump should refresh Power Surge')
        assertSurgeStage(holder, 1, 115, 'refreshed')
    end)

    it('Power Surge refresh restores the full 60 s after a relog shortened it', function()
        local holder = surgeHolder(false)
        holder.useAbility()
        holder.held.duration = 15
        holder.act('weaponskill')
        assert(holder.held.refreshes == 1 and holder.held.durationAtRefresh == 60,
            'the refresh should set 60 s first, got ' .. tostring(holder.held.durationAtRefresh))
    end)

    it('Life Surge III refresh restores the ability duration', function()
        local actions, env = loadActions({})
        local names = env.bahamut
        local effect = { duration = 15, refreshes = 0 }
        function effect.setDuration(value) effect.duration = value end
        function effect.refreshTime()
            effect.refreshes = effect.refreshes + 1
            effect.durationAtRefresh = effect.duration
        end
        local caster = makeSource(
            {
                statusEffects =
                {
                    hasStatusEffect = function(id) return id == names.statusEffect.LIFE_SURGE_III end,
                    getStatusEffect = function(id)
                        if id == names.statusEffect.LIFE_SURGE_III then return effect end
                    end,
                    removeStatusEffect = function() end,
                },
            })
        local action = { doAction = function() end, tryStatus = function() end }
        local params = { statusDuration = 180 }
        local ability = loadCommand(env, 'scripts/actions/abilities/life_surge.lua')
        ability.onUseAbility(caster, makeTarget(), params, action, nil)
        assert(effect.refreshes == 1 and effect.durationAtRefresh == 180,
            'the refresh should set 180 s first, got ' .. tostring(effect.durationAtRefresh))
    end)

    it('Power Surge ignores an ordinary ability and a spell', function()
        local holder = surgeHolder(false)
        holder.useAbility()
        holder.act('ability', 5)
        holder.act('spell', 5)
        assert(holder.held.refreshes == 0, 'an ability or spell should not refresh Power Surge')
        assert(holder.held.extra == 0, 'an ability or spell should not count')
        assertSurgeStage(holder, 1, 115, 'untouched')
    end)

    it('Power Surge I becomes II on the fourth action and not the third', function()
        for _, withTrait in ipairs({ false, true }) do
            local holder = surgeHolder(withTrait)
            holder.useAbility()
            holder.act('weaponskill', 3)
            assert(holder.held.id == holder.ids[1] and holder.replacements == 0, 'three actions should keep stage I')
            assert(holder.held.refreshes == 3, 'each of the three should refresh')
            holder.act('jump')
            assert(holder.held.id == holder.ids[2] and holder.replacements == 1, 'the fourth action should give stage II')
            assert(holder.held.duration == 60 and holder.held.extra == 0, 'stage II starts a 60 s hold at count zero')
            assert(holder.held.tier == (withTrait and 2 or 0), 'the replacement keeps the Enhanced Power Surge tier')
        end
    end)

    it('Power Surge II becomes III on the tenth action and not the ninth', function()
        local holder = surgeHolder(true)
        holder.useAbility()
        holder.act('weaponskill', 4)
        holder.act('weaponskill', 9)
        assert(holder.held.id == holder.ids[2] and holder.replacements == 1,
            'nine actions under stage II should keep it, counting from zero')
        holder.act('jump')
        assert(holder.held.id == holder.ids[3] and holder.replacements == 2, 'the tenth action should give stage III')
        assert(holder.held.duration == 60 and holder.held.extra == 0, 'stage III starts a 60 s hold at count zero')
    end)

    it('Power Surge III only refreshes', function()
        local holder = surgeHolder(false)
        holder.useAbility()
        holder.act('weaponskill', 14)
        local stage = holder.held
        holder.act('weaponskill', 30)
        assert(holder.held == stage and holder.replacements == 2, 'stage III should stay held and unreplaced')
        assert(stage.refreshes == 30, 'every action should refresh stage III')
        assertSurgeStage(holder, 3, 346, 'stage III')
    end)

    it('Power Surge ends when the ability is used at any stage', function()
        for stage = 1, 3 do
            local holder = surgeHolder(false)
            holder.useAbility()
            holder.act('weaponskill', ({ 0, 4, 14 })[stage])
            assertSurgeStage(holder, stage, ({ 115, 231, 346 })[stage], 'stage ' .. stage)
            holder.useAbility()
            assert(holder.held == nil, 'using the ability again should end stage ' .. stage)
            assert(holder.applied == 1, 'the ability should not apply a new stage when it ends one')
            assert(holder.attack() == 0 and holder.defense() == 0, 'ending stage ' .. stage .. ' should leave no modifier')
        end
    end)

    it('Power Surge counts an area weaponskill once', function()
        local holder = surgeHolder(false)
        holder.useAbility()
        for index = 1, 3 do
            holder.act('weaponskill', 1, { aoeTargetIndex = index })
        end

        assert(holder.held.extra == 1 and holder.held.refreshes == 1, 'three targets should count as one action')
    end)

    -- Second Wind pushes the rounded heal. Level, class, INT, the trait and
    -- the math.random roll are stubbed; a roll of 0.5 is variance 1.0.
    local function secondWindHeal(options)
        local actions, env = loadActions({ options.roll or 0.50 })
        local secondWind = loadCommand(env, 'scripts/actions/abilities/second_wind.lua')
        local source, calls = makeSource(
            {
                getLevel = function()
                    return options.level
                end,
                getClass = function()
                    return options.class or 1
                end,
                getMod = function(modId)
                    return modId == 6 and (options.int or 0) or 0
                end,
                hasTrait = function(traitId)
                    return options.trait == true and traitId == 27120
                end,
            })
        local target = makeTarget(0x100)

        actions.run(secondWind, source, target, makeCommand({ commandType = 2 }))

        assert(#calls == 1, 'Second Wind should push exactly one row')
        return calls[1][3]
    end

    it('Second Wind heals itself with no hit roll', function()
        -- Self-target path: the script owns its +-2.6% variance roll and the
        -- actions pushes directly with no hit/crit/defense rolls.
        local actions, env = loadActions({ 0.50 })
        local secondWind = loadCommand(env, 'scripts/actions/abilities/second_wind.lua')
        local source, calls = makeSource()
        local target = makeTarget(0x100)

        actions.run(secondWind, source, target, makeCommand({ commandType = 2 }))

        assert(#calls == 1 and calls[1][3] == 88,
            'level-10 Second Wind at variance 1.0 should heal 88, got ' ..
            tostring(calls[1][3]))
    end)

    it('Second Wind hits its captured level anchors exactly', function()
        -- Lv26 200, Lv27 209, Lv30 241, Lv50 580, held above.
        assert(secondWindHeal({ level = 26 }) == 200, 'Lv26 should heal 200')
        assert(secondWindHeal({ level = 27 }) == 209, 'Lv27 should heal 209')
        assert(secondWindHeal({ level = 30 }) == 241, 'Lv30 should heal 241')
        assert(secondWindHeal({ level = 50 }) == 580, 'Lv50 should heal 580')
        assert(secondWindHeal({ level = 60 }) == 580, 'Lv60 should hold 580')
    end)

    it('Second Wind interpolates between anchors and extends below Lv26', function()
        -- Lv28 is 209 + 32 / 3 = 219.67 and Lv29 is 230.33.
        assert(secondWindHeal({ level = 28 }) == 220, 'Lv28 should heal 220')
        assert(secondWindHeal({ level = 29 }) == 230, 'Lv29 should heal 230')
        -- Lv35 is 241 + 339 / 4 = 325.75.
        assert(secondWindHeal({ level = 35 }) == 326, 'Lv35 should heal 326')
        -- Lv6 (learn level) anchors at 60, linear up to Lv26, held
        -- at 60 below Lv6.
        assert(secondWindHeal({ level = 25 }) == 193, 'Lv25 should heal 193')
        assert(secondWindHeal({ level = 10 }) == 88, 'Lv10 should heal 88')
        assert(secondWindHeal({ level = 7 }) == 67, 'Lv7 should heal 67')
        assert(secondWindHeal({ level = 6 }) == 60, 'Lv6 should heal 60')
        assert(secondWindHeal({ level = 1 }) == 60, 'Lv1 should hold 60')
    end)

    it('Second Wind adds half INT for a Pugilist only', function()
        assert(secondWindHeal({ level = 30, class = 2, int = 100 }) == 291,
            'Pugilist Lv30 with INT 100 should heal 241 + 50')
        assert(secondWindHeal({ level = 30, class = 2, int = 101 }) == 292,
            'a half HP of INT should round up')
        assert(secondWindHeal({ level = 30, class = 1, int = 100 }) == 241,
            'a non-Pugilist should ignore INT')
    end)

    it('Second Wind applies Enhanced Second Wind after the INT term', function()
        assert(secondWindHeal({ level = 50, trait = true }) == 725,
            'Lv50 with the trait should heal 580 * 1.25')
        assert(secondWindHeal({ level = 30, trait = true }) == 301,
            'Lv30 with the trait should heal 301.25 rounded')
        assert(secondWindHeal({ level = 30, class = 2, int = 100, trait = true }) == 364,
            'Pugilist Lv30 with INT 100 and the trait should heal 363.75 rounded')
    end)

    it('Second Wind variance spans 0.974 to 1.026 and rounds to nearest', function()
        -- 209 * 0.974 = 203.566 and 209 * 1.026 = 214.434.
        assert(secondWindHeal({ level = 27, roll = 0 }) == 204,
            'low edge at Lv27 should round 203.566 up to 204')
        assert(secondWindHeal({ level = 27, roll = 1 }) == 214,
            'high edge at Lv27 should round 214.434 down to 214')
        -- 580 * 0.974 = 564.92 and 580 * 1.026 = 595.08.
        assert(secondWindHeal({ level = 50, roll = 0 }) == 565,
            'low edge at Lv50 should round 564.92 up to 565')
        assert(secondWindHeal({ level = 50, roll = 1 }) == 595,
            'high edge at Lv50 should round 595.08 down to 595')
    end)

    it('self Cure with a fractional amount pushes 1, not a Miss', function()
        local actions, env = loadActions({ 0.5 })
        local cure = loadCommand(env, 'scripts/actions/spells/cure.lua')
        local source, calls = makeSource(
            {
                getMod = function(modId)
                    return modId == 24 and 0.2 or 0
                end,
            })
        local target = makeTarget(0x100)

        actions.run(cure, source, target, makeCommand({ commandType = 3, basePotency = 1000 }))

        assert(#calls == 1 and calls[1][3] == 1,
            'self Cure should heal 1, got ' .. tostring(calls[1] and calls[1][3]))
    end)

    it('Cure scales with potency and received modifiers', function()
        -- Non-CNJ at magnitude 1000: 1.10 * HMP 100 = 110, CURE_POTENCY
        -- +20% -> 132, target HEALING_RECEIVED +10% -> 145.2, variance 1.0
        -- -> 145.
        local actions, env = loadActions({ 0.50, 0.50 })
        local cure = loadCommand(env, 'scripts/actions/spells/cure.lua')
        local mods = { [24] = 100, [169] = 20 }
        local source, calls = makeSource(
            {
                getMod = function(modId)
                    return mods[modId] or 0
                end,
            })
        local target = makeTarget(0x200,
            {
                getMod = function(modId)
                    return modId == 170 and 10 or 0
                end,
            })

        actions.run(cure, source, target, makeCommand({ commandType = 3, basePotency = 1000 }))

        assert(#calls == 1 and calls[1][3] == 145,
            'Cure should heal 145, got ' .. tostring(calls[1][3]))
    end)

    it('keeps mob-to-mob healing out of hostile magic rolls', function()
        local actions, env = loadActions({ 0.5, 0.5 })
        local cure = loadCommand(env, 'scripts/actions/spells/cure.lua')
        local source, calls = makeSource(
            {
                actorId = NPC_FLOOR + 1,
                isPlayer = false,
                getLevel = function() return 1 end,
            })
        actions.run(cure, source, makeTarget(NPC_FLOOR + 2), makeCommand(
            {
                commandType = 3,
                commandId = 27346,
                actionType = 3,
                basePotency = 1000,
                sourceLevel = 1,
                targetLevel = 50,
                targetMagicEvasion = 10000,
                targetMagicResistance = 100,
            }))
        assert(#calls == 1 and calls[1][2] == NPC_FLOOR + 2 and calls[1][3] == 27,
            'Lv1 mob Cure should restore 27 regardless of target defenses')
    end)

    it('Cure applies three percent variance once on another player', function()
        for _, edge in ipairs({ { 0, 613 }, { 1, 651 } }) do
            local actions, env = loadActions({ edge[1], 0.5 })
            local cure = loadCommand(env, 'scripts/actions/spells/cure.lua')
            local source, calls = makeSource(
                {
                    getClass = function() return 23 end,
                    getMod = function(id) return id == 24 and 484 or (id == 7 and 303 or 0) end,
                })
            actions.run(cure, source, makeTarget(0x200), makeCommand(
                { commandType = 3, commandId = 27346, basePotency = 1000 }))
            assert(calls[1][3] == edge[2], 'Cure variance edge should heal ' .. edge[2])
        end
    end)

    -- Curaga on another member delivers its pool share exactly. Non-CNJ
    -- HMP 1000 at magnitude 3400 gives 3740 before the cast's variance.
    local function curagaHeal(roll, hps, index, received)
        local _, env = loadActions({ roll })
        local curaga = loadCommand(env, 'scripts/actions/spells/curaga.lua')
        local source, calls = makeSource(
            {
                getMod = function(modId)
                    return modId == 24 and 1000 or 0
                end,
            })
        local target = makeTarget(0x200,
            {
                getMod = function(modId)
                    return modId == 170 and (received or 0) or 0
                end,
            })
        local maxHps = {}
        for i = 1, #hps do
            maxHps[i] = 5000
        end

        -- onBattleCommand loads the dispatch's member snapshot.
        curaga.onBattleCommand(source, target, makeCommand(
            {
                commandType = 3,
                commandId = 27348,
                basePotency = 3400,
                aoeTargetHp = hps,
                aoeTargetMaxHp = maxHps,
                aoeTargetIndex = index,
            }))

        assert(#calls == 1, 'Curaga should push exactly one row')
        return calls[1][3]
    end

    it('Curaga gives other members their exact pool share', function()
        assert(curagaHeal(0.0, { 1000, 1000 }, 1) == 1816, 'per-target RNG should not move the varied pool share')
        assert(curagaHeal(1.0, { 1000, 1000 }, 2) == 1816, 'all targets should share the cast variance')
        -- The three hurt members drain the pool before the nearly full one
        -- reaches their level, so it takes nothing.
        local leftOut = curagaHeal(0.5, { 4880, 1000, 1000, 1000 }, 1)
        assert(leftOut == 0, 'a member left out of the pool should heal 0, got ' .. tostring(leftOut))
        assert(curagaHeal(0.5, { 1000 }, 1, 50) == 1816,
            'healing received should not lift a share past the member cap')
    end)

    it('Thunder rolls resist tiers then retail-shaped damage', function()
        -- Resist is well under 50 at equal levels: 0.50*100=50 misses the
        -- tier, variance 0.50 selects 1.00, crit 99.0 misses. Lv50 Thunder
        -- (magnitude 1050) with INT 249 and potency 58: 1.05 * 237.47 spell
        -- unit * 1.096 stat ratio (half the 1.192 attack term, half the
        -- expected INT x0.5 term) * 1.0 level = 273.
        local actions, env = loadActions({ 0.50, 0.50, 99.0 })
        local thunder = loadCommand(env, 'scripts/actions/spells/thunder.lua')
        local source, sourceCalls = makeSource()
        local target, targetCalls = makeTarget()
        local command = makeCommand(
            {
                commandType = 3,
                commandId = 27313,
                basePotency = 1050,
                sourceLevel = 50,
                targetLevel = 50,
                sourceIntelligence = 249,
                sourceAttackMagicPotency = 58,
                statusId = 999,
                statusDuration = 30,
                statusChance = 1,
            })

        actions.run(thunder, source, target, command)

        assert(#sourceCalls == 1 and sourceCalls[1][1] == 'push',
            'Thunder should push one damage row')
        assert(sourceCalls[1][3] == 273,
            'Lv50 Thunder should deal 273, got ' ..
            tostring(sourceCalls[1][3]))
        assert(#targetCalls == 1 and targetCalls[1][1] == 'addstatus',
            'Thunder should attempt its status at full chance')
        assert(targetCalls[1][2] == 999,
            'status id should be 999, got ' .. tostring(targetCalls[1][2]))
    end)

    for _, row in ipairs(
        {
            -- Lv50 Stone (magnitude 950) with zero INT and attack magic: a
            -- player caster blends the 0.794 attack term (240 level base over
            -- 302.25) with the 0.452 INT and MND x0.25 term (expected MND 205
            -- over 249 + 205) to 0.623; a mob caster sits at 1. Stone scales
            -- magnitude by 1.1, partial resists by 0.75, and crits by 1.21.
            { name = 'normal',                  rolls = { 0.5, 0.5, 0.5 },       amount = { 155, 248 }, critical = 0 },
            { name = 'partial resist',          rolls = { 0.01, 0.5, 0.5, 0.5 }, amount = { 116, 186 }, critical = 0 },
            { name = 'critical',                rolls = { 0.5, 0.5, 0.0 },       amount = { 188, 300 }, critical = 1 },
            { name = 'partial resist critical', rolls = { 0.01, 0.5, 0.5, 0.0 }, amount = { 140, 225 }, critical = 1 },
            { name = 'full resist',             rolls = { 0.0, 0.0, 0.0, 0.0 },  amount = { 0, 0 },     critical = 0 },
        }) do
        it('Stone prepares ' .. row.name .. ' damage before native shield consumption', function()
            for _, mobCaster in ipairs({ false, true }) do
                local actions, env = loadActions(row.rolls)
                local stone = loadCommand(env, 'scripts/actions/spells/stone.lua')
                local pushed = {}
                local source = makeSource(
                    {
                        actorId = mobCaster and NPC_FLOOR + 1 or 0x100,
                        pushActionResult = function(_self, targetId, amount, critical)
                            pushed[#pushed + 1] = { targetId, amount, critical }
                        end,
                    })
                local targetId = mobCaster and 0x100 or NPC_FLOOR + 1
                local target = makeTarget(targetId)
                actions.run(stone, source, target, makeCommand(
                    {
                        commandType = 3,
                        commandId = 27355,
                        basePotency = 950,
                        sourceActorId = source.actorId,
                        targetActorId = targetId,
                        sourceLevel = 50,
                        targetLevel = 50,
                        sourceMagicAccuracy = 1000,
                        targetMagicEvasion = 0,
                        sourceIntelligence = 0,
                        sourceAttackMagicPotency = 0,
                        sourceElementalSkill = 0,
                        targetMagicResistance = 0,
                    }))
                assert(#pushed == 1 and pushed[1][1] == targetId)
                assert(pushed[1][2] == row.amount[mobCaster and 2 or 1] and pushed[1][3] == row.critical,
                    'the native shield owner must receive the already resisted and critical-adjusted amount, got ' ..
                    tostring(pushed[1][2]))
            end
        end)
    end

    it('applies monster family affinities by the attack spell element', function()
        local function damage(element, affinity, mobCaster)
            local actions, env = loadActions({ 0.5, 0.5, 0.99 })
            local fire = loadCommand(env, 'scripts/actions/spells/fire.lua')
            local source, calls = makeSource({ actorId = mobCaster and NPC_FLOOR + 2 or 0x100 })
            local target = makeTarget(mobCaster and 0x200 or NPC_FLOOR + 1)
            actions.run(fire, source, target, makeCommand(
                {
                    commandType = 3,
                    commandId = 27310,
                    actionProperty = element,
                    basePotency = 1000,
                    sourceLevel = 50,
                    targetLevel = 50,
                    sourceMagicAccuracy = 1000,
                    targetElementalAffinity = affinity,
                }))
            return calls[1][3]
        end
        local neutral = damage(5)
        local affinities = { 0.7, 1.0, 1.2, 1.1, 0.9, 1.1 }
        for element = 5, 10 do
            assert(damage(element, affinities) == math.floor(neutral * affinities[element - 4]),
                'affinity must use actionProperty ' .. element)
        end

        assert(damage(0, affinities) == neutral, 'unaspected spells must remain neutral')
        assert(damage(5, { 0, 1, 1, 1, 1, 1 }) == 0, 'zero affinity must nullify damage')
        assert(damage(5, affinities, true) == damage(5, nil, true), 'player defenders have no family affinity')
    end)

    it('Thunder fully resists on the fourth tier', function()
        -- Resist halves per tier (about 15/7.5/3.75/1.9 here): draws 5/2/1/0.5
        -- walk all four tiers to FullResist: pushes amount 0, no variance or
        -- crit rolls follow.
        local actions, env = loadActions({ 0.05, 0.02, 0.01, 0.005 })
        local thunder = loadCommand(env, 'scripts/actions/spells/thunder.lua')
        local source, sourceCalls = makeSource()
        local target = makeTarget()

        actions.run(thunder, source, target, makeCommand(
            {
                commandType = 3,
                commandId = 27313,
            }))

        assert(#sourceCalls == 1 and sourceCalls[1][3] == 0,
            'a fully resisted Thunder should push amount 0')
    end)

    it('Bad Breath applies its six level-adjusted effects after a landed hit', function()
        -- Hit, variance, and crit rolls precede six independent status rolls.
        -- A two-level advantage raises the listed chances by .08; each value
        -- below would fail its unadjusted threshold and pass the adjusted one.
        local actions, env = loadActions(
            {
                0.10,
                0.50,
                99.0,
                0.62,
                0.82,
                0.92,
                0.77,
                0.82,
                0.72,
            })
        local badBreath = loadCommand(env, 'scripts/actions/mobskills/bad_breath.lua')
        local source = makeSource({ actorId = NPC_FLOOR + 10 })
        local target, targetCalls = makeTarget(0x200)

        actions.run(badBreath, source, target, makeCommand(
            {
                commandType = 4,
                commandId = 23285,
                sourceLevel = 12,
                targetLevel = 10,
                basePotency = 100,
            }))

        local expected =
        {
            { 223005, 0,  20, 0 },
            { 223014, 0,  30, 0 },
            { 223011, 10, 30, 0 },
            { 223007, 20, 30, 0 },
            { 228021, 0,  30, 0 },
            { 223003, 0,  30, 0 },
        }
        assert(#targetCalls == #expected,
            'a landed Bad Breath should roll all six statuses independently')
        for index, effect in ipairs(expected) do
            local call = targetCalls[index]
            assert(call[1] == 'addstatus' and call[2] == effect[1],
                'Bad Breath status order/id mismatch at ' .. tostring(index))
            assert(call[3] == 0 and call[4] == effect[2] and
                call[5] == effect[3] and call[6] == effect[4],
                'Bad Breath magnitude/duration mismatch at ' .. tostring(index))
        end
    end)

    it('Bad Breath does not apply effects when its damage attempt misses', function()
        local actions, env = loadActions({ 0.99 })
        local badBreath = loadCommand(env, 'scripts/actions/mobskills/bad_breath.lua')
        local source = makeSource({ actorId = NPC_FLOOR + 10 })
        local target, targetCalls = makeTarget(0x200)

        actions.run(badBreath, source, target, makeCommand(
            {
                commandType = 4,
                commandId = 23285,
                sourceLevel = 10,
                targetLevel = 10,
                basePotency = 100,
            }))

        assert(#targetCalls == 0,
            'a missed Bad Breath should not attempt any status effects')
    end)

    it('targetForcedMiss turns a mob skill into a zero row with no rider and no rolls', function()
        -- An empty roll queue asserts that no hit, variance or status roll runs.
        local actions, env = loadActions({})
        local badBreath = loadCommand(env, 'scripts/actions/mobskills/bad_breath.lua')
        local source, sourceCalls = makeSource({ actorId = NPC_FLOOR + 10 })
        local target, targetCalls = makeTarget(0x200)

        actions.run(badBreath, source, target, makeCommand(
            {
                commandType = 4,
                commandId = 23285,
                sourceLevel = 12,
                targetLevel = 10,
                basePotency = 100,
                targetForcedMiss = 1,
            }))

        assert(#sourceCalls == 1 and sourceCalls[1][1] == 'push' and
            sourceCalls[1][2] == 0x200 and sourceCalls[1][3] == 0,
            'a forced miss should push one zero-amount row for the target')
        assert(#targetCalls == 0,
            'a forced miss should land no status rider')
    end)

    it('targetForcedMiss misses a hostile spell before any resist roll', function()
        local actions, env = loadActions({})
        local thunder = loadCommand(env, 'scripts/actions/spells/thunder.lua')
        local source, sourceCalls = makeSource({ actorId = NPC_FLOOR + 10 })
        local target, targetCalls = makeTarget(0x200)

        actions.run(thunder, source, target, makeCommand(
            {
                commandType = 3,
                commandId = 27313,
                basePotency = 1050,
                sourceLevel = 50,
                targetLevel = 50,
                statusId = 999,
                statusDuration = 30,
                statusChance = 1,
                targetForcedMiss = 1,
            }))

        assert(#sourceCalls == 1 and sourceCalls[1][3] == 0,
            'a forced spell miss should push amount 0')
        assert(#targetCalls == 0, 'a forced spell miss should land no status')
    end)

    it('targetForcedMiss leaves an unflagged dispatch to roll normally', function()
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local source, calls = makeSource()

        actions.run(whirlwind, source, makeTarget(), makeCommand({ targetForcedMiss = 0 }))

        assert(#calls == 1 and calls[1][3] == 100,
            'targetForcedMiss 0 should resolve the hit as usual')
    end)

    it('Bad Breath halves remaining resistance for notorious monster casters', function()
        local actions, env = loadActions(
            {
                0.10,
                0.50,
                99.0,
                0.70,
                0.99,
                0.99,
                0.99,
                0.99,
                0.99,
            })
        local badBreath = loadCommand(env, 'scripts/actions/mobskills/bad_breath.lua')
        local source = makeSource({ actorId = NPC_FLOOR + 10 })
        local target, targetCalls = makeTarget(0x200)

        actions.run(badBreath, source, target, makeCommand(
            {
                commandType = 4,
                commandId = 23285,
                sourceLevel = 10,
                targetLevel = 10,
                sourceIsNotorious = 1,
                basePotency = 100,
            }))

        assert(#targetCalls == 1 and targetCalls[1][2] == 223005,
            'an NM caster should pass the 0.70 roll after raising paralysis chance to 0.775')
    end)

    it('Esuna aborts with no cleansable effect on the target', function()
        local actions, env = loadActions({})
        local esuna = loadCommand(env, 'scripts/actions/spells/esuna.lua')
        local source, sourceCalls = makeSource()
        local target, targetCalls = makeTarget(0x200)

        actions.run(esuna, source, target, makeCommand({ commandType = 3 }))

        assert(#sourceCalls == 0, 'aborted Esuna should push no rows')
        assert(#targetCalls == 0, 'aborted Esuna should touch no statuses')
    end)

    it('container MP and absorb actions use one heal route', function()
        local actions = loadActions({})
        local fake =
        {
            onUseWeaponSkill = function(caster, _target, _params, _action, container)
                container.addMPAction(caster.actorId, 1, 25)
                container.addHPAbsorbAction(caster.actorId, 2, 40)
            end,
        }
        local source, calls = makeSource()

        actions.run(fake, source, makeTarget(), makeCommand())

        assert(#calls == 2, 'expected MP apply and one drain heal row')
        assert(calls[1][1] == 'addmp' and calls[1][2] == 25,
            'addMPAction should restore 25 MP')
        assert(calls[2][1] == 'push' and calls[2][2] == source.actorId and
            calls[2][3] == 40,
            'addHPAbsorbAction should ship a 40 HP drain heal row')
    end)

    for _, spell in ipairs({ 'aspir', 'absorb_tp' }) do
        it(spell .. ' retains its resource recovery message', function()
            local _, env = loadActions({})
            env.dofile('scripts/enum/game_message.lua')
            local command = loadCommand(env, 'scripts/actions/spells/' .. spell .. '.lua')
            local caster = { actorId = 0x100, mp = 90, mpMax = 100, tp = 2990 }
            local target = { mp = 40, tp = 40 }
            local remaining, recovered, message
            target.setMP = function(_self, value) remaining = value end
            target.setTP = target.setMP
            local function absorb(actorId, messageId, amount)
                assert(actorId == 0x100)
                message, recovered = messageId, amount
            end

            command.onSpellCast(caster, target, { basePotency = 25 },
                {
                    doActionNoDamage = function() end,
                    tryStatus = function() return true end,
                }, { addMPAbsorbAction = absorb, addTPAbsorbAction = absorb })

            assert(remaining == 30 and recovered == 10,
                'absorption must retain the resource cap')
            assert(message == 33007, 'recovery message identity must stay unchanged')
        end)
    end

    it('Benediction heals missing HP to full', function()
        local actions, env = loadActions({})
        local benediction = loadCommand(env, 'scripts/actions/abilities/benediction.lua')
        local source, calls = makeSource()
        local target = makeTarget(0x200,
            {
                getHP = function()
                    return 40
                end,
                getMaxHP = function()
                    return 100
                end,
            })

        actions.run(benediction, source, target, makeCommand({ commandType = 2 }))

        assert(#calls == 1 and calls[1][3] == 60,
            'Benediction should heal the missing 60, got ' .. tostring(calls[1][3]))
    end)

    it('fires onPositional when the bonus matches the facing', function()
        local actions = loadActions({})
        local fired = false
        local fake =
        {
            onWeaponSkillPrepare = function()
                return 0
            end,
            onWeaponSkillStart = function()
            end,
            onPositional = function()
                fired = true
            end,
            onUseWeaponSkill = function()
            end,
        }

        actions.run(fake, makeSource(), makeTarget(),
            makeCommand({ positionBonus = 4, hitDirection = 4 }))
        assert(fired == true, 'rear bonus from the rear should fire onPositional')

        fired = false
        actions.run(fake, makeSource(), makeTarget(),
            makeCommand({ positionBonus = 4, hitDirection = 1 }))
        assert(fired == false, 'rear bonus from the front should not fire')
    end)

    it('honours server-projected combo state', function()
        local actions = loadActions({})
        local comboSeen = false
        local fake =
        {
            onWeaponSkillPrepare = function()
                return 0
            end,
            onWeaponSkillStart = function()
            end,
            onCombo = function(_caster, _target, params)
                comboSeen = params.isCombo
            end,
            onUseWeaponSkill = function()
            end,
        }

        actions.run(fake, makeSource(), makeTarget(),
            makeCommand({ comboStep = 1, comboId1 = 555, isCombo = 1 }))
        assert(comboSeen == true, 'server isCombo should run onCombo')
    end)

    it('provides bahamut.utils.clamp inside the sandbox', function()
        local actions, env = loadActions({})
        assert(env.bahamut.utils.clamp ~= nil, 'the sandbox should load bahamut.utils.clamp')
        assert(env.bahamut.utils.clamp(5, 0, 10) == 5, 'clamp should pass through')
        assert(env.bahamut.utils.clamp(-1, 0, 10) == 0, 'clamp should floor')
        assert(env.bahamut.utils.clamp(11, 0, 10) == 10, 'clamp should cap')
        assert(actions ~= nil, 'actions module should load')
    end)
    it('uses typed NPC physical-hit options without changing player defaults', function()
        for _, sourceCase in ipairs({ { false, false }, { true, true }, { nil, true } }) do
            local actions, env = loadActions({ 0, 0.5, 0.99 })
            local observed
            env.bahamut.combat.physicalHitRate.calculate = function(_, _, options)
                observed = options
                return 1
            end
            local source = makeSource({ isPlayer = sourceCase[1], actorId = NPC_FLOOR + 93 })
            local target = { actorId = 0x100 }
            local leaf = loadCommand(env, 'scripts/actions/mobskills/default.lua')
            actions.run(leaf, source, target,
                {
                    commandId = 23001,
                    commandType = env.bahamut.commandType.WEAPONSKILL,
                    actionType = env.bahamut.actionType.PHYSICAL,
                    basePotency = 100,
                    sourceLevel = 47,
                    targetLevel = 47,
                })
            assert(observed ~= nil)
            assert(observed.attackerIsPlayer == sourceCase[2])
            assert(observed.defenderIsMob == false)
            assert(observed.attackerLevel == 47 and observed.defenderLevel == 47)
        end
    end)

    it('preserves physical no-damage caller arguments for NPC and player defaults', function()
        for _, sourceCase in ipairs({ { false, false }, { true, true }, { nil, true } }) do
            local actions, env = loadActions({ 0 })
            local observed
            env.bahamut.combat.physicalHitRate.calculate = function(accuracy, evasion, options)
                assert(accuracy == 123 and evasion == 456)
                observed = options
                return 1
            end
            local source, calls = makeSource(
                { isPlayer = sourceCase[1], actorId = NPC_FLOOR + 93 })
            local target = makeTarget(0x100)
            local landed
            local leaf =
            {
                onUseWeaponSkill = function(caster, actionTarget, params, action, container)
                    landed = action.doActionNoDamage(caster, actionTarget, params, container)
                end,
            }
            actions.run(leaf, source, target, makeCommand(
                {
                    actionType = env.bahamut.actionType.PHYSICAL,
                    sourceAccuracy = 123,
                    targetEvasion = 456,
                    sourceLevel = 47,
                    targetLevel = 49,
                }))
            assert(landed == true and observed ~= nil)
            assert(observed.attackerIsPlayer == sourceCase[2])
            assert(observed.defenderIsMob == false)
            assert(observed.attackerLevel == 47 and observed.defenderLevel == 49)
            assert(#calls == 1 and calls[1][1] == 'push')
            assert(calls[1][2] == target.actorId and calls[1][3] == 0)
        end
    end)


    it('PGL full selected leaves retain positional effects and complete immunity', function()
        local rows =
        {
            { 'pummel',          27110, 1,  1, 0,      0,  0 },
            { 'concussive_blow', 27111, 10, 2, 223007, 30, 0 },
            { 'pounce',          27114, 4,  4, 223015, 10, 0 },
            { 'haymaker',        27119, 0,  1, 223015, 10, 0.75 },
        }
        for _, row in ipairs(rows) do
            for _, immune in ipairs({ 0, 1 }) do
                local actions, env = loadActions({ 0.1, 0.9, 0.4, 0.1 })
                local leaf = loadCommand(env, 'scripts/actions/weaponskills/' .. row[1] .. '.lua')
                local source = makeSource({ actorId = NPC_FLOOR + 1, isPlayer = false })
                local target, calls = makeTarget(0x100)
                actions.run(leaf, source, target, makeCommand(
                    {
                        commandId = row[2],
                        sourceActorId = source.actorId,
                        targetActorId = target.actorId,
                        sourceAccuracy = 1000,
                        sourceLevel = 27,
                        targetLevel = 27,
                        positionBonus = row[3],
                        hitDirection = row[4],
                        isCombo = 0,
                        statusId = row[5],
                        statusDuration = row[6],
                        statusChance = row[7],
                        statusImmune = immune,
                    }))
                local count = 0
                for _, call in ipairs(calls) do
                    if call[1] == 'addstatus' then
                        count = count + 1
                        assert(call[2] == row[5] and call[4] == 0 and call[5] == row[6])
                    end
                end

                local expected = (row[5] == 0 or immune == 1) and 0 or 1
                assert(count == expected)
            end
        end
    end)
    it('LNC full selected leaves preserve non-combo positional and Stun outcomes', function()
        local rows =
        {
            { 'true_thrust',   27269, 1,  1, 0,      0, 0 },
            { 'heavy_thrust',  27273, 0,  1, 223015, 4, 0.75 },
            { 'impulse_drive', 27275, 10, 2, 0,      0, 0 },
            { 'feint',         27278, 0,  1, 0,      0, 0 },
        }
        for _, row in ipairs(rows) do
            local actions, env = loadActions({ 0.1, 0.9, 0.4, 0.1 })
            local leaf = loadCommand(env, 'scripts/actions/weaponskills/' .. row[1] .. '.lua')
            local captured
            local finish = leaf.onUseWeaponSkill
            leaf.onUseWeaponSkill = function(caster, target, params, action, container)
                captured = params
                return finish(caster, target, params, action, container)
            end
            local source, sourceCalls = makeSource(
                {
                    actorId = NPC_FLOOR + 88,
                    isPlayer = false,
                    getClass = function() return 8 end,
                    getLevel = function() return 39 end,
                })
            local target, calls = makeTarget(0x100)
            actions.run(leaf, source, target, makeCommand(
                {
                    commandId = row[2],
                    sourceActorId = source.actorId,
                    targetActorId = target.actorId,
                    basePotency = 100,
                    sourceAccuracy = 1000,
                    sourceLevel = 39,
                    targetLevel = 39,
                    positionBonus = row[3],
                    hitDirection = row[4],
                    isCombo = 0,
                    statusId = row[5],
                    statusDuration = row[6],
                    statusChance = row[7],
                }))
            assert(captured ~= nil)
            if row[2] == 27269 then assert(captured.accuracyModifier == 50) end

            if row[2] == 27275 then
                assert(captured.basePotency == 125 and captured.bonusCritRate ~= 200)
            end

            local count, damaged = 0, false
            for _, call in ipairs(sourceCalls) do
                if call[1] == 'push' and call[3] > 0 then damaged = true end
            end

            for _, call in ipairs(calls) do
                if call[1] == 'addstatus' then
                    count = count + 1
                    assert(call[2] == 223015 and call[4] == 0 and call[5] == 4)
                end
            end

            assert(damaged and count == (row[2] == 27273 and 1 or 0))
        end
    end)

    it('MRD full leaves keep authored status and native positional potency', function()
        local rows =
        {
            { 'heavy_swing',       27190, 1,  1, 0,      0,  0 },
            { 'skull_sunder',      27191, 0,  1, 0,      0,  0 },
            { 'brutal_swing',      27193, 10, 2, 0,      0,  0 },
            { 'maim',              27194, 0,  1, 0,      0,  0 },
            { 'path_of_the_storm', 27196, 4,  4, 228021, 30, 0 },
            { 'fracture',          27198, 0,  1, 223013, 8,  0.75 },
            { 'overpower',         27199, 0,  1, 0,      0,  0 },
        }
        for _, row in ipairs(rows) do
            local actions, env = loadActions({ 0.1, 0.9, 0.4, 0.1 })
            local leaf = loadCommand(env, 'scripts/actions/weaponskills/' .. row[1] .. '.lua')
            local source, sourceCalls = makeSource({ actorId = NPC_FLOOR + 1, isPlayer = false })
            local target, calls = makeTarget(0x100)
            local observed
            local finish = leaf.onUseWeaponSkill
            leaf.onUseWeaponSkill = function(caster, actionTarget, params, action, container)
                observed = params
                return finish(caster, actionTarget, params, action, container)
            end
            actions.run(leaf, source, target, makeCommand(
                {
                    commandId = row[2],
                    sourceActorId = source.actorId,
                    targetActorId = target.actorId,
                    sourceAccuracy = 1000,
                    sourceLevel = 43,
                    targetLevel = 43,
                    positionBonus = row[3],
                    hitDirection = row[4],
                    isCombo = 0,
                    statusId = row[5],
                    statusDuration = row[6],
                    statusChance = row[7],
                }))
            local count = 0
            for _, call in ipairs(calls) do
                if call[1] == 'addstatus' then
                    count = count + 1
                    assert(call[2] == row[5] and call[5] == row[6])
                end
            end

            assert(count == (row[5] ~= 0 and 1 or 0))
            assert(observed.basePotency == (row[2] == 27193 and 120 or 100))
            if row[2] == 27190 then assert(observed.accuracyModifier == 50) end

            assert(#sourceCalls > 0)
        end
    end)

    -- Runs one leaf against a fresh target with low rolls and returns the status
    -- durations it applied and the params it finished with.
    local function conditionalRun(path, hook, overrides)
        local actions, env = loadActions({ 0.01, 0.5, 0.99, 0.01 })
        local leaf = loadCommand(env, path)
        local observed
        local finish = leaf[hook]
        leaf[hook] = function(caster, target, params, action, container)
            observed = params
            return finish(caster, target, params, action, container)
        end
        local source = makeSource()
        local target, calls = makeTarget()
        local command = makeCommand(
            { sourceAccuracy = 1000, sourceLevel = 50, targetLevel = 50, basePotency = 100, isCombo = 0 })
        for key, value in pairs(overrides) do
            command[key] = value
        end

        actions.run(leaf, source, target, command)
        local durations = {}
        for _, call in ipairs(calls) do
            if call[1] == 'addstatus' and call[2] == 223015 then
                durations[#durations + 1] = call[5]
            end
        end

        return durations, observed
    end

    it('Heavy Swing gains accuracy only from the front', function()
        for _, row in ipairs({ { 1, 50 }, { 4, 0 } }) do
            local _, params = conditionalRun('scripts/actions/weaponskills/heavy_swing.lua', 'onUseWeaponSkill',
                { commandId = 27190, positionBonus = 1, hitDirection = row[1] })
            assert(params.accuracyModifier == row[2])
        end
    end)

    it('stuns only when the client condition of the skill is met', function()
        local thrust = { 'scripts/actions/weaponskills/heavy_thrust.lua', 'onUseWeaponSkill', 27273, 4, 4 }
        local tackle = { 'scripts/actions/abilities/shoulder_tackle.lua', 'onUseAbility', 27108, 10, 2 }
        local rain = { 'scripts/actions/weaponskills/rain_of_death.lua', 'onUseWeaponSkill', 27232, 5, 4 }
        -- leaf, chance in the catalog, command fields, expected stun duration
        local rows =
        {
            { thrust, 0.75, { targetIsAttackingSource = 0 } },
            { thrust, 0.75, { targetIsAttackingSource = 1 },              4 },
            { thrust, 0.75, { targetIsAttackingSource = 1, isCombo = 1 }, 10 },
            { tackle, 0.75, { targetHasSourceEnmity = 1 } },
            { tackle, 0.75, { targetHasSourceEnmity = 0 },                10 },
            { rain,   0,    {} },
            { rain,   0,    { isCombo = 1 },                              5 },
        }
        for index, row in ipairs(rows) do
            local leaf = row[1]
            local overrides =
            {
                commandId = leaf[3],
                commandType = leaf[5],
                statusId = 223015,
                statusDuration = leaf[4],
                statusChance = row[2],
            }
            for key, value in pairs(row[3]) do
                overrides[key] = value
            end

            local durations = conditionalRun(leaf[1], leaf[2], overrides)
            assert(#durations == (row[4] and 1 or 0) and durations[1] == row[4], 'row ' .. index)
        end
    end)

    it('rolls the Rampage stun of Steel Cyclone at 75 percent', function()
        -- the hit roll, the status roll, the expected stun count
        for index, row in ipairs({ { 0.01, 0.74, 1 }, { 0.01, 0.76, 0 }, { 0.9999, 0.01, 0 } }) do
            local actions, env = loadActions({ row[1], 0.5, 0.99, row[2] })
            local leaf = loadCommand(env, 'scripts/actions/weaponskills/steel_cyclone.lua')
            local rampage = { setExtra = function() end }
            local source = makeSource(
                {
                    statusEffects =
                    {
                        getStatusEffect = function(id)
                            return id == env.bahamut.statusEffect.RAMPAGE2 and rampage or nil
                        end,
                    },
                })
            local target, calls = makeTarget()
            actions.run(leaf, source, target, makeCommand(
                {
                    commandId = 27192,
                    sourceAccuracy = 1000,
                    sourceLevel = 50,
                    targetLevel = 50,
                    isCombo = 0,
                    targetIsAttackingSource = 1,
                    statusId = 223015,
                    statusDuration = 10,
                }))

            local count = 0
            for _, call in ipairs(calls) do
                if call[1] == 'addstatus' and call[2] == 223015 then count = count + 1 end
            end

            assert(count == row[3], 'row ' .. index)
        end
    end)

    it('MRD Path positional chance and Heavy immunity preserve damage', function()
        for _, row in ipairs({ { 1, 0 }, { 4, 0 }, { 4, 1 } }) do
            local actions, env = loadActions({ 0.1, 0.9, 0.4, 0.1 })
            local leaf = loadCommand(env, 'scripts/actions/weaponskills/path_of_the_storm.lua')
            local source, sourceCalls = makeSource({ actorId = NPC_FLOOR + 1, isPlayer = false })
            local target, calls = makeTarget(0x100)
            actions.run(leaf, source, target, makeCommand(
                {
                    commandId = 27196,
                    positionBonus = 4,
                    hitDirection = row[1],
                    sourceAccuracy = 1000,
                    statusId = 228021,
                    statusDuration = 30,
                    statusChance = 0,
                    statusImmune = row[2],
                    isCombo = 0,
                }))
            local count = 0
            for _, call in ipairs(calls) do if call[1] == 'addstatus' then count = count + 1 end end

            assert(count == (row[1] == 4 and row[2] == 0 and 1 or 0))
            local damage = 0
            for _, call in ipairs(sourceCalls) do if call[1] == 'push' then damage = damage + call[3] end end

            assert(damage > 0)
        end
    end)

    it('calls the normal landed event for hits including zero damage, never misses', function()
        local function exercise(roll, potency)
            local _, env = loadActions({ roll, 1.0, 0.5 })
            local hits = 0
            local source =
            {
                actorId = 0x40000001,
                isPlayer = false,
                getClass = function() return 7 end,
                onNormalActionHit = function(self, id, target)
                    assert(id == 27259 and target == 0x100)
                    hits = hits + 1
                end,
                pushActionResult = function() end,
            }
            local target = { actorId = 0x100, statusEffects = {} }
            local leaf =
            {
                onUseAbility = function(caster, defender, params, action, container)
                    action.amount = potency
                    action.doAction(caster, defender, params, container)
                end,
            }
            env.bahamut.actions.run(leaf, source, target,
                {
                    commandId = 27259,
                    commandType = env.bahamut.commandType.ABILITY,
                    actionType = env.bahamut.actionType.PHYSICAL,
                    basePotency = potency,
                    sourceLevel = 28,
                    targetLevel = 28,
                    sourceAccuracy = 100,
                    targetEvasion = 100,
                })
            return hits
        end
        assert(exercise(0.0, 100) == 1)
        assert(exercise(0.0, 0) == 1)
        assert(exercise(1.0, 100) == 0)
    end)

    it('Raging Strike tier hook caps Light Shot only', function()
        local _, env = loadActions({})
        env.dofile('scripts/enum/action.lua')
        local effect = env.dofile('scripts/effects/raging_strike2.lua')
        local tier = 0
        local holder = { getTier = function() return tier end, setTier = function(value) tier = value end }
        for _ = 1, 4 do effect.onHit(holder, {}, {}, { id = 27259 }, {}, {}) end

        assert(tier == 3)
        tier = 1
        effect.onHit(holder, {}, {}, { id = 27228 }, {}, {})
        assert(tier == 1)
    end)

    -- A player's Raging Strike keeps its stacks (0-3) in the status extra and
    -- shows the Enhanced Raging Strike trait as magnitude 150.
    local function ragingHolder(env, stacks, magnitude, overrides)
        local held = { extra = stacks }
        local effect =
        {
            getMagnitude = function() return magnitude end,
            getTier = function() return 1 end,
            getExtra = function() return held.extra end,
            setExtra = function(value) held.extra = value end,
        }
        local source, calls, removed = holdingSource(env.bahamut.statusEffect.RAGING_STRIKE2, effect, overrides)
        return source, calls, removed, held
    end

    -- Each swing consumes a hit roll, a variance roll (0.5 reads 1.0) and a
    -- crit roll that misses.
    local function swingRolls(count)
        local queue = {}
        for _ = 1, count do
            queue[#queue + 1] = 0.10
            queue[#queue + 1] = 0.50
            queue[#queue + 1] = 99.0
        end

        return queue
    end

    -- Without a weapon model a hit is the potency (100) plus 0.36 per point of
    -- the Attack modifier, so a modifier of 100 gives 136 and each Raging
    -- Strike stack adds 5 percent of those 36 points.
    local function lightShotCommand(env, overrides)
        local command = makeCommand(
            {
                commandId = 27259,
                commandType = env.bahamut.commandType.ABILITY,
                actionType = env.bahamut.actionType.PHYSICAL,
                sourceAttackModifier = 100,
            })
        for key, value in pairs(overrides or {}) do
            command[key] = value
        end

        return command
    end

    it('Raging Strike stacks per landed Light Shot to three and adds 5 percent damage per stack', function()
        local actions, env = loadActions(swingRolls(4))
        local lightShot = loadCommand(env, 'scripts/actions/abilities/light_shot.lua')
        local source, calls, removed, held = ragingHolder(env, 0, 100)
        local expectedDamage = { 136, 138, 140, 141 }
        local expectedStacks = { 1, 2, 3, 3 }

        for swing = 1, 4 do
            actions.run(lightShot, source, makeTarget(), lightShotCommand(env))
            local row = calls[#calls]
            assert(row[3] == expectedDamage[swing],
                'swing ' .. swing .. ' should deal ' .. expectedDamage[swing] .. ', got ' .. tostring(row[3]))
            assert(held.extra == expectedStacks[swing],
                'swing ' .. swing .. ' should leave ' .. expectedStacks[swing] .. ' stacks, got ' .. tostring(held.extra))
        end

        assert(#removed == 0, 'Raging Strike should stay held while stacking')
    end)

    it('Enhanced Raging Strike raises the stack bonus by half', function()
        local actions, env = loadActions(swingRolls(1))
        local lightShot = loadCommand(env, 'scripts/actions/abilities/light_shot.lua')
        local source, calls = ragingHolder(env, 2, 150)

        actions.run(lightShot, source, makeTarget(), lightShotCommand(env))

        assert(calls[#calls][3] == 141,
            'two traited stacks should add 15 percent Attack, got ' .. tostring(calls[#calls][3]))
    end)

    it('Raise offers revival to its target and Enhanced Raise suppresses the Weakness aftermath', function()
        local _, env = loadActions({})
        local raise = loadCommand(env, 'scripts/actions/spells/raise.lua')

        for _, enhanced in ipairs({ false, true }) do
            local offers = {}
            local caster =
            {
                hasTrait = function(traitId)
                    return enhanced and traitId == env.bahamut.trait.ENHANCED_RAISE
                end,
            }
            local target =
            {
                offerRaise = function(_self, suppressPenalty)
                    table.insert(offers, suppressPenalty)
                end,
            }

            raise.onSpellCast(caster, target, {}, { doAction = function() end }, {})

            assert(#offers == 1 and offers[1] == enhanced,
                'Raise should offer once with suppressPenalty ' .. tostring(enhanced))
        end
    end)

    it('Raging Strike adds a stack for every hit of a landed Light Shot', function()
        local actions, env = loadActions(swingRolls(1))
        local lightShot = loadCommand(env, 'scripts/actions/abilities/light_shot.lua')
        local source, _, _, held = ragingHolder(env, 0, 100)

        actions.run(lightShot, source, makeTarget(), lightShotCommand(env, { numHits = 2 }))
        assert(held.extra == 2, 'two Barrage hits should add two stacks, got ' .. tostring(held.extra))

        local cappedActions, cappedEnv = loadActions(swingRolls(1))
        local cappedShot = loadCommand(cappedEnv, 'scripts/actions/abilities/light_shot.lua')
        local cappedSource, _, _, cappedHeld = ragingHolder(cappedEnv, 2, 100)
        cappedActions.run(cappedShot, cappedSource, makeTarget(), lightShotCommand(cappedEnv, { numHits = 3 }))
        assert(cappedHeld.extra == 3, 'stacks should cap at three, got ' .. tostring(cappedHeld.extra))
    end)

    -- The attacker block a weapon-modelled swing reads from its dispatch.
    local function weaponDispatch(env, classId, level)
        local expected = env.bahamut.stats.expectedForLevel(classId, level)
        return
        {
            sourceClassId = classId,
            sourceLevel = level,
            targetLevel = level,
            sourceStrength = expected.strength,
            sourceVitality = expected.vitality,
            sourceDexterity = expected.dexterity,
            sourceIntelligence = expected.intelligence,
            sourceMind = expected.mind,
            sourcePiety = expected.piety,
            sourceAttack = expected.attack - expected.strength * 2 / 3,
            sourceAttackModifier = 0,
            sourceWeaponDamagePower = 100,
            sourceWeaponDelayMs = 3000,
        }
    end

    it('Raging Strike raises Attack ahead of the stat ratio, so the swing gains less than the stack bonus', function()
        local function swing(stacks)
            local actions, env = loadActions(swingRolls(1))
            local lightShot = loadCommand(env, 'scripts/actions/abilities/light_shot.lua')
            local source, calls = ragingHolder(env, stacks, 100)
            actions.run(lightShot, source, makeTarget(), lightShotCommand(env, weaponDispatch(env, 7, 50)))
            return calls[#calls][3]
        end

        local plain = swing(0)
        local boosted = swing(3)
        assert(boosted > plain, 'stacks should raise the weapon swing, got ' .. boosted .. ' vs ' .. plain)
        assert(boosted < plain * 1.15,
            'the ratio weights Attack, so the swing should rise by under 15 percent, got ' .. boosted .. ' vs ' .. plain)
    end)

    it('Raging Strike also raises player auto-attack damage and enmity and resets on an auto-attack miss', function()
        local function swing(stacks, missed)
            local actions, env = loadActions(missed and { 0.99 } or { 0.10, 0.50, 0.50 })
            local autoAttack = loadCommand(env, 'scripts/actions/auto_attack.lua')
            local pushed
            local source, _, _, held = ragingHolder(env, stacks, 100,
                {
                    pushActionResult = function(_, _, amount, _, _, enmityModifier)
                        pushed = { amount = amount, enmity = enmityModifier }
                    end,
                })
            local command = weaponDispatch(env, 4, 50)
            command.sourceAccuracy = 100
            command.targetEvasion = 100
            command.targetDefense = 0
            command.targetVitality = 0
            autoAttack.onBattleCommand(source, makeTarget(), command)
            return pushed, held
        end

        local plain = swing(0)
        local boosted, held = swing(3)
        assert(boosted.amount > plain.amount, 'stacks should raise an auto-attack hit')
        assert(boosted.enmity == 1.25, 'a held Raging Strike should raise auto-attack enmity')
        assert(held.extra == 3, 'an auto-attack hit should add no stack')

        local missed, missHeld = swing(3, true)
        assert(missed.amount == 0 and missHeld.extra == 0, 'an auto-attack miss should reset the stacks')
    end)

    it('a missed swing drops Raging Strike for the later hits of the same auto-attack', function()
        local function swings(stacks)
            -- Two swings: the first misses, the second hits.
            local actions, env = loadActions({ 0.99, 0.10, 0.50, 0.50 })
            local autoAttack = loadCommand(env, 'scripts/actions/auto_attack.lua')
            local pushed = {}
            local source, _, _, held = ragingHolder(env, stacks, 100,
                {
                    getMod = function(modifierId)
                        return modifierId == env.bahamut.modifier.HIT_COUNT and 1 or 0
                    end,
                    pushActionResult = function(_, _, amount)
                        pushed[#pushed + 1] = amount
                    end,
                })
            local command = weaponDispatch(env, 4, 50)
            command.sourceAccuracy = 100
            command.targetEvasion = 100
            command.targetDefense = 0
            command.targetVitality = 0
            autoAttack.onBattleCommand(source, makeTarget(), command)
            return pushed, held
        end

        local boosted, held = swings(3)
        local plain = swings(0)
        assert(boosted[1] == 0 and boosted[2] > 0, 'the first swing should miss and the second hit')
        assert(held.extra == 0, 'the miss should reset the stacks')
        assert(boosted[2] == plain[2],
            'the later hit should use the base without stacks, got ' .. boosted[2] .. ' vs ' .. plain[2])
    end)

    it('Quelling Strike scales every auto-attack swing by 0.8', function()
        local actions, env = loadActions({ 0.10, 0.50, 0.50 })
        local autoAttack = loadCommand(env, 'scripts/actions/auto_attack.lua')
        local pushed = {}
        local source = holdingSource(env.bahamut.statusEffect.QUELLING_STRIKE, heldEffect(300),
            {
                pushActionResult = function(_, _, amount, _, _, enmityModifier)
                    pushed[#pushed + 1] = { amount = amount, enmity = enmityModifier }
                end,
            })
        local command = weaponDispatch(env, 4, 50)
        command.sourceAccuracy = 100
        command.targetEvasion = 100
        command.targetDefense = 0
        command.targetVitality = 0

        autoAttack.onBattleCommand(source, makeTarget(), command)

        assert(#pushed == 1 and pushed[1].amount > 0 and math.abs(pushed[1].enmity - 0.8) < 1e-9,
            'the auto-attack should scale enmity by 0.8')
    end)

    it('Raging Strike only counts Light Shot hits and resets on any missed physical attack', function()
        local actions, env = loadActions({ 0.10, 0.50, 99.0, 0.99, 0.99 })
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local lightShot = loadCommand(env, 'scripts/actions/abilities/light_shot.lua')
        local source, calls, removed, held = ragingHolder(env, 1, 100)

        actions.run(whirlwind, source, makeTarget(), makeCommand({ sourceAttackModifier = 100 }))
        assert(calls[#calls][3] == 138, 'a stack should lift any physical hit, got ' .. tostring(calls[#calls][3]))
        assert(held.extra == 1, 'only Light Shot should add a stack')

        actions.run(whirlwind, source, makeTarget(), makeCommand())
        assert(calls[#calls][3] == 0 and held.extra == 0, 'a missed weaponskill should reset the stacks')

        held.extra = 3
        actions.run(lightShot, source, makeTarget(), lightShotCommand(env))
        assert(calls[#calls][3] == 0 and held.extra == 0, 'a missed Light Shot should reset the stacks')
        assert(#removed == 0, 'a reset should keep the status')
    end)

    it('Raging Strike raises physical enmity by a quarter and leaves spells and mobs alone', function()
        local function enmityFor(commandType, actorId)
            local actions, env = loadActions({})
            local source = ragingHolder(env, 0, 100, { actorId = actorId })
            local target, targetCalls = makeTarget(actorId == nil and 0x100 + 1 or 0x100)
            local leaf =
            {
                onUseWeaponSkill = function(caster, victim, params, action, container)
                    action.enmity = 100
                    action.doAction(caster, victim, params, container)
                end,
                onSpellCast = function(caster, victim, params, action, container)
                    action.enmity = 100
                    action.doAction(caster, victim, params, container)
                end,
            }
            -- No amount is set, so only the enmity is emitted.
            actions.run(leaf, source, target, makeCommand({ commandType = env.bahamut.commandType[commandType] }))
            for _, call in ipairs(targetCalls) do
                if call[1] == 'enmity' then
                    return call[4]
                end
            end
        end

        assert(enmityFor('WEAPONSKILL') == 125, 'a physical command should gain a quarter')
        assert(enmityFor('SPELL') == 100, 'a spell should keep its enmity')
        assert(enmityFor('WEAPONSKILL', NPC_FLOOR + 5) == 100, 'a mob holder should keep its enmity')
    end)

    it('carries combo and zero enmity multipliers on damage results', function()
        for _, multiplier in ipairs({ 1, 2.75, 0 }) do
            local actions = loadActions({ 0.5, 0.5, 0.5 })
            local emitted
            local source = makeSource(
                {
                    pushActionResult = function(_, targetId, amount, crit, absorb, enmityModifier)
                        emitted = { amount = amount, enmityModifier = enmityModifier }
                    end,
                })
            local target, calls = makeTarget()
            local leaf =
            {
                onUseWeaponSkill = function(caster, victim, params, action, container)
                    if multiplier ~= 1 then params.enmityModifier = multiplier end

                    action.amount = 100
                    action.doAction(caster, victim, params, container)
                end,
            }
            actions.run(leaf, source, target, makeCommand())
            assert(emitted ~= nil and emitted.amount > 0)
            assert(emitted.enmityModifier == multiplier)
            assert(#calls == 0, 'damage enmity must not emit flat enmity')
        end
    end)

    it('selected Flash applies source Blind and flat enmity without physical damage', function()
        local actions, env = loadActions({})
        local result
        local source = makeSource(
            {
                actorId = NPC_FLOOR + 910,
                isPlayer = false,
                getLevel = function() return 50 end,
                hasTrait = function(id) return id == 27161 end,
                pushActionResult = function(_, ...) result = { ... } end,
            })
        local target, calls = makeTarget(0x100)
        local module = loadCommand(env, 'scripts/actions/abilities/flash.lua')
        actions.run(module, source, target, makeCommand(
            {
                commandType = env.bahamut.commandType.ABILITY,
                commandId = 27145,
                gladiatorStatus = 1,
                sourceActorId = source.actorId,
                targetActorId = target.actorId,
                actionType = 4,
                statusId = 223007,
                statusChance = 0,
                statusDuration = 10,
                aoeType = 0,
                aoeRange = 8,
                aoeTarget = 0,
            }))
        assert(#calls == 2)
        assert(calls[1][1] == 'enmity' and calls[1][2] == target.actorId and
            calls[1][3] == source.actorId and calls[1][4] == 380)
        assert(calls[2][1] == 'addstatus' and calls[2][2] == 223007 and
            calls[2][4] == 0 and calls[2][5] == 10)
        assert(result[1] == target.actorId and result[2] == 0 and
            result[5] == 536870912 + 223007 and result[6] == 30101 and result[9] == 1 and result[10] == 1)
    end)

    it('GLA NPC leaves retain noncombo and source positional outcomes', function()
        for _, row in ipairs(
            {
                { 'fast_blade',   27150, 1, 1, 0, 0, 0 }, { 'flat_blade', 27151, 0, 1, 0, 0, 0 },
                { 'savage_blade', 27152, 0, 1, 0, 0, 0 }, { 'riot_blade', 27154, 4, 4, 223038, 30, 0 },
                { 'riot_blade', 27154, 4, 1, 223038, 30, 0 }, { 'shield_bash', 27156, 0, 1, 223015, 5, 0.75 },
                { 'phalanx',    27158, 0, 1, 0,      0,  0 },
            }) do
            local actions, env = loadActions({ 0.4, 0.4, 0.4, 0.4 })
            local source, sourceCalls = makeSource({ actorId = NPC_FLOOR + 910, isPlayer = false })
            local target, calls = makeTarget(0x100)
            local module = loadCommand(env, 'scripts/actions/weaponskills/' .. row[1] .. '.lua')
            local captured
            local start = module.onWeaponSkillStart
            module.onWeaponSkillStart = function(c, t, p)
                captured = p
                if start ~= nil then
                    return start(c, t, p)
                end
            end
            actions.run(module, source, target, makeCommand(
                {
                    commandType = env.bahamut.commandType.WEAPONSKILL,
                    commandId = row[2],
                    sourceActorId = source.actorId,
                    targetActorId = target.actorId,
                    actionType = 1,
                    sourceAccuracy = 1000,
                    sourceLevel = 40,
                    targetLevel = 40,
                    basePotency = 100,
                    positionBonus = row[3],
                    hitDirection = row[4],
                    isCombo = 0,
                    statusId = row[5],
                    statusDuration = row[6],
                    statusChance = row[7],
                }))
            assert(captured and captured.isCombo == false)
            assert(captured.basePotency == (row[2] == 27150 and 120 or 100))
            if row[2] == 27151 then assert(captured.enmityModifier == nil) end

            local statuses = 0
            for _, call in ipairs(calls) do
                if call[1] == 'addstatus' then
                    statuses = statuses + 1
                    if row[2] == 27154 then assert(call[2] == 223038 and call[4] == 100 and call[5] == 30) end
                end
            end

            assert(statuses == ((row[2] == 27154 and row[4] == 4 or row[2] == 27156) and 1 or 0))
            local damage = false
            for _, call in ipairs(sourceCalls) do if call[1] == 'push' and call[3] > 0 then damage = true end end

            assert(damage)
        end
    end)

    -- A player Archer shot against an expected mob: one hit, no crit.
    local function archerShot(commandType, ammoDamagePower)
        local actions, env = loadActions({ 0.0, 0.5, 0.99 })
        local source, calls = makeSource({ actorId = 0x100, isPlayer = true })
        local target = makeTarget(NPC_FLOOR + 1)
        local leaf =
        {
            onUseWeaponSkill = function(caster, actionTarget, params, action, container)
                action.amount = params.basePotency
                action.doAction(caster, actionTarget, params, container)
            end,
            onUseAbility = function(caster, actionTarget, params, action, container)
                action.amount = params.basePotency
                action.doAction(caster, actionTarget, params, container)
            end,
        }
        local expected = bahamut.stats.expectedForLevel(7, 20)
        actions.run(leaf, source, target, makeCommand(
            {
                commandType = commandType(env),
                actionType = env.bahamut.actionType.PHYSICAL,
                basePotency = 100,
                sourceAccuracy = 1000,
                sourceLevel = 20,
                targetLevel = 20,
                sourceClassId = 7,
                sourceStrength = expected.strength,
                sourceVitality = expected.vitality,
                sourceDexterity = expected.dexterity,
                sourceIntelligence = expected.intelligence,
                sourceMind = expected.mind,
                sourcePiety = expected.piety,
                sourceWeaponDamagePower = 46,
                sourceWeaponDelayMs = 3000,
                sourceWeaponAmmoDamagePower = ammoDamagePower,
            }))
        assert(#calls == 1 and calls[1][1] == 'push', 'the shot should push one row')
        return calls[1][3]
    end

    it('adds the bow ammunition damage to a player weaponskill only', function()
        local function weaponskill(env)
            return env.bahamut.commandType.WEAPONSKILL
        end
        local function ability(env)
            return env.bahamut.commandType.ABILITY
        end
        local bare = archerShot(weaponskill, 0)
        local loaded = archerShot(weaponskill, 23)
        -- Weaponskill damage follows (damage + ammunition) / delay: 69 over 46.
        assert(loaded > bare, 'ammunition should raise a weaponskill: ' .. bare .. ' to ' .. loaded)
        assert(math.abs(loaded / bare - 69 / 46) < 0.05,
            'a 23 ammunition bow should deal 1.5 times the bare bow, got ' .. loaded / bare)
        assert(archerShot(ability, 23) == archerShot(ability, 0), 'an ability shot ignores ammunition')
    end)

    -- Self-target abilities resolve on the caster; this recorder stands in
    -- for the caster's status collection.
    local function makeSelfCaster(overrides, held)
        local statusCalls = {}
        local caster, calls = makeSource(overrides)
        caster.statusEffects =
        {
            addStatusEffect = function(...)
                table.insert(statusCalls, { 'addstatus', ... })
            end,
            removeStatusEffect = function(...)
                table.insert(statusCalls, { 'removestatus', ... })
            end,
            getStatusEffect = function(statusId)
                return held ~= nil and held[statusId] or nil
            end,
        }
        return caster, calls, statusCalls
    end

    local function heldEffect(tier)
        return { getTier = function() return tier end }
    end

    it('Antagonize applies its 15 s status at tier 0, or tier 2 with the AF head', function()
        for _, row in ipairs({ { false, 0 }, { true, 2 } }) do
            local actions, env = loadActions({})
            local module = loadCommand(env, 'scripts/actions/abilities/antagonize.lua')
            local caster, calls, statusCalls = makeSelfCaster(
                {
                    hasItemEquippedInSlot = function(itemId, slot)
                        return row[1] and itemId == 8013503 and slot == 8
                    end,
                })
            actions.run(module, caster, caster, makeCommand(
                {
                    commandType = env.bahamut.commandType.ABILITY,
                    commandId = 27187,
                    targetActorId = caster.actorId,
                    statusId = 223251,
                    statusDuration = 15,
                    statusChance = 1,
                }))
            assert(#calls == 1 and calls[1][3] == 0, 'Antagonize should push its one 0 status row')
            assert(#statusCalls == 1 and statusCalls[1][1] == 'addstatus' and
                statusCalls[1][2] == 223251 and statusCalls[1][3] == row[2] and
                statusCalls[1][4] == 0 and statusCalls[1][5] == 15,
                'Antagonize should add 223251 tier ' .. row[2] .. ' for 15 s')
        end
    end)

    it('Antagonize scales Provoke enmity to 825, or 908 at tier 2', function()
        for _, row in ipairs({ { 1, 825 }, { 2, 908 } }) do
            local actions, env = loadActions({})
            local provoke = loadCommand(env, 'scripts/actions/abilities/provoke.lua')
            local caster = makeSelfCaster(
                { getLevel = function() return 50 end },
                { [223251] = heldEffect(row[1]) })
            local target, calls = makeTarget()
            actions.run(provoke, caster, target, makeCommand(
                { commandType = env.bahamut.commandType.ABILITY, commandId = 27180 }))
            assert(#calls == 1 and calls[1][1] == 'enmity' and calls[1][4] == row[2],
                'Antagonize tier ' .. row[1] .. ' Provoke should add ' .. row[2] ..
                ' enmity, got ' .. tostring(calls[1] and calls[1][4]))
        end
    end)

    it('Mighty Strikes applies its 15 s status and pushes only its status row', function()
        local actions, env = loadActions({})
        local module = loadCommand(env, 'scripts/actions/abilities/mighty_strikes.lua')
        local caster, calls, statusCalls = makeSelfCaster()
        actions.run(module, caster, caster, makeCommand(
            {
                commandType = env.bahamut.commandType.ABILITY,
                commandId = 27189,
                targetActorId = caster.actorId,
                statusId = 223252,
                statusDuration = 15,
                statusChance = 1,
            }))
        assert(#calls == 1 and calls[1][3] == 0)
        assert(#statusCalls == 1 and statusCalls[1][2] == 223252 and
            statusCalls[1][3] == 0 and statusCalls[1][5] == 15)
    end)

    it('Mighty Strikes crits a Marauder hit without a crit roll', function()
        -- Hit and variance only; the queue runs dry if a crit roll is drawn.
        local actions, env = loadActions({ 0.10, 0.50 })
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local caster, calls = makeSelfCaster(nil, { [223252] = heldEffect(1) })
        actions.run(whirlwind, caster, makeTarget(), makeCommand({ sourceClassId = 4 }))
        assert(#calls == 1 and calls[1][3] == 121,
            'a held Mighty Strikes hit should crit for 121, got ' ..
            tostring(calls[1] and calls[1][3]))

        actions, env = loadActions({ 0.10, 0.50, 99.0 })
        whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        caster, calls = makeSelfCaster(nil, { [223252] = heldEffect(1) })
        actions.run(whirlwind, caster, makeTarget(), makeCommand({ sourceClassId = 2 }))
        assert(#calls == 1 and calls[1][3] == 100,
            'a non-Marauder holder should roll its crit as usual')
    end)

    -- Berserk (27183) applies BERSERK2; the follow-ups must read that instance.
    -- The holder comes from the real Berserk command: the status recorder keeps
    -- what the command adds, and the handle methods are dot calls as in
    -- production. Combo admission is the native server decision (isCombo), so
    -- the spec supplies it as dispatch does. The server adds stacks on landed
    -- hits, so the spec seeds the count after applying.
    local function berserkCaster(actions, env, enhanced, stacks)
        local held, mods = {}, {}
        local caster, calls = makeSelfCaster(
            {
                hasTrait = function(traitId)
                    return enhanced and traitId == env.bahamut.trait.ENHANCED_BERSERK
                end,
                addMod = function(id, amount) table.insert(mods, { 'add', id, amount }) end,
                subtractMod = function(id, amount) table.insert(mods, { 'sub', id, amount }) end,
            }, held)
        caster.statusEffects.addStatusEffect = function(statusId, tier)
            local effect = { extra = 0 }
            effect.getTier = function() return tier end
            effect.getExtra = function() return effect.extra end
            effect.setExtra = function(value) effect.extra = value end
            held[statusId] = effect
        end

        local berserk = loadCommand(env, 'scripts/actions/abilities/berserk.lua')
        actions.run(berserk, caster, caster, makeCommand(
            {
                commandType = env.bahamut.commandType.ABILITY,
                commandId = 27183,
                targetActorId = caster.actorId,
                statusId = 223207,
                statusDuration = 30,
                statusChance = 1,
            }))
        assert(#calls == 1 and calls[1][3] == 0 and held[223207] ~= nil and held[223160] == nil,
            'Berserk should apply 223207 and not 223160, with one 0 status row')
        held[223207].extra = stacks
        return caster, held[223207], mods
    end

    local function holderOf223160(stacks)
        local mods = {}
        local effect = { extra = stacks, getTier = function() return 1 end }
        effect.getExtra = function() return effect.extra end
        effect.setExtra = function(value) effect.extra = value end
        local caster = makeSelfCaster(
            {
                addMod = function(id, amount) table.insert(mods, { 'add', id, amount }) end,
                subtractMod = function(id, amount) table.insert(mods, { 'sub', id, amount }) end,
            }, { [223160] = effect })
        return caster, effect, mods
    end

    -- Each helper builds its holder after the env so it shares the roll queue.
    local function comboDamage(makeHolder)
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local whirlwind = loadCommand(env, 'scripts/actions/weaponskills/whirlwind.lua')
        local caster, effect, mods = makeHolder(actions, env)
        local pushed
        local recorder = caster.pushActionResult
        caster.pushActionResult = function(self, targetActorId, amount)
            pushed = amount
            return recorder(self, targetActorId, amount)
        end
        actions.run(whirlwind, caster, makeTarget(), makeCommand({ isCombo = 1 }))
        return pushed, effect, mods
    end

    local function godsbaneAccuracy(makeHolder)
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local godsbane = loadCommand(env, 'scripts/actions/weaponskills/godsbane.lua')
        local calculate = env.bahamut.combat.physicalHitRate.calculate
        local skillModifier
        env.bahamut.combat.physicalHitRate.calculate = function(accuracy, evasion, options)
            skillModifier = options.skillModifier
            return calculate(accuracy, evasion, options)
        end
        local caster, effect, mods = makeHolder(actions, env)
        actions.run(godsbane, caster, makeTarget(), makeCommand({ commandId = 27195 }))
        return skillModifier, effect, mods
    end

    local function plainHolder()
        local caster = makeSelfCaster()
        return caster
    end

    it('Whirlwind combo reads the applied Berserk and resets its stacks', function()
        local plain = comboDamage(plainHolder)
        assert(plain ~= nil, 'the plain combo should deal damage')

        local damage, effect, mods = comboDamage(function(actions, env)
            return berserkCaster(actions, env, true, 3)
        end)
        assert(math.abs(damage - plain * 1.5) <= 1,
            'a Berserk holder combo should deal 1.5 times potency: ' .. plain .. ' to ' .. tostring(damage))
        assert(effect.extra == 0, 'the Berserk stacks should reset')
        assert(#mods == 0, 'the stacks derive their stats, so the reset writes no modifier')
    end)

    it('Godsbane reads the applied Berserk, adds 50 accuracy and resets its stacks', function()
        local plainAccuracy = godsbaneAccuracy(plainHolder)
        assert(plainAccuracy == 0, 'Godsbane without Berserk should add no accuracy')

        local accuracy, effect, mods = godsbaneAccuracy(function(actions, env)
            return berserkCaster(actions, env, false, 2)
        end)
        assert(accuracy == 50, 'a Berserk holder should add 50 accuracy, got ' .. tostring(accuracy))
        assert(effect.extra == 0 and #mods == 0, 'Godsbane should reset a held Berserk without modifier writes')
    end)

    it('Berserk follow-ups ignore the unapplied 223160 status', function()
        local plain = comboDamage(plainHolder)
        local damage, effect, mods = comboDamage(function() return holderOf223160(3) end)
        assert(damage == plain and effect.extra == 3 and #mods == 0,
            'a holder of only 223160 should get no Berserk branch from Whirlwind')

        local accuracy
        accuracy, effect, mods = godsbaneAccuracy(function() return holderOf223160(3) end)
        assert(accuracy == 0 and effect.extra == 3 and #mods == 0,
            'a holder of only 223160 should get no Berserk branch from Godsbane')
    end)

    it('Presence of Mind applies its 30 s status from both command rows', function()
        for _, row in ipairs({ { 'presence_of_mind', 27344 }, { 'presence_of_mind_common', 26529 } }) do
            local actions, env = loadActions({})
            local module = loadCommand(env, 'scripts/actions/abilities/' .. row[1] .. '.lua')
            local caster, calls, statusCalls = makeSelfCaster()
            actions.run(module, caster, caster, makeCommand(
                {
                    commandType = env.bahamut.commandType.ABILITY,
                    commandId = row[2],
                    targetActorId = caster.actorId,
                    statusId = 223116,
                    statusDuration = 30,
                    statusChance = 1,
                }))
            assert(#calls == 1 and calls[1][3] == 0, row[1] .. ' should push its one 0 status row')
            assert(#statusCalls == 1 and statusCalls[1][2] == 223116 and
                statusCalls[1][3] == 0 and statusCalls[1][5] == 30,
                row[1] .. ' should add 223116 for 30 s')
        end
    end)

    it('Refill pushes one 0 row and no status or enmity from both command rows', function()
        for _, row in ipairs({ { 'refill', 27258, 0x100 }, { 'arrow_stock', 22310, NPC_FLOOR + 1 } }) do
            -- The enemy-targeted row rolls a hit before its 0 row; the self row draws nothing.
            local actions, env = loadActions({ 0.10, 0.50, 0.50, 0.50 })
            local module = loadCommand(env, 'scripts/actions/abilities/' .. row[1] .. '.lua')
            local caster, calls, statusCalls = makeSelfCaster()
            local target, targetCalls = makeTarget(row[3])
            actions.run(module, caster, target, makeCommand(
                {
                    commandType = env.bahamut.commandType.ABILITY,
                    commandId = row[2],
                    targetActorId = row[3],
                    basePotency = 25,
                }))
            assert(#calls == 1 and calls[1][3] == 0 and #statusCalls == 0 and #targetCalls == 0,
                row[1] .. ' should push one 0 row and nothing else, got ' .. #calls .. ' rows (' ..
                tostring(calls[1] and calls[1][3]) .. '), ' .. #statusCalls .. ' status, ' ..
                #targetCalls .. ' target (' .. tostring(targetCalls[1] and targetCalls[1][1]) .. ')')
        end
    end)

    it('Spinning Heel ends Hundred Fists and applies its 20 s status', function()
        local actions, env = loadActions({})
        local module = loadCommand(env, 'scripts/actions/abilities/spinning_heel.lua')
        local caster, calls, statusCalls = makeSelfCaster()
        actions.run(module, caster, caster, makeCommand(
            {
                commandType = env.bahamut.commandType.ABILITY,
                commandId = 27107,
                targetActorId = caster.actorId,
                statusId = 223245,
                statusDuration = 20,
                statusChance = 1,
            }))
        assert(#calls == 1 and calls[1][3] == 0)
        assert(#statusCalls == 2)
        assert(statusCalls[1][1] == 'removestatus' and statusCalls[1][2] == 223244)
        assert(statusCalls[2][1] == 'addstatus' and statusCalls[2][2] == 223245 and
            statusCalls[2][3] == 0 and statusCalls[2][5] == 20)
    end)

    it('Hundred Fists ends Spinning Heel before it applies', function()
        local actions, env = loadActions({})
        local module = loadCommand(env, 'scripts/actions/abilities/hundred_fists.lua')
        local caster, calls, statusCalls = makeSelfCaster()
        actions.run(module, caster, caster, makeCommand(
            {
                commandType = env.bahamut.commandType.ABILITY,
                commandId = 27106,
                targetActorId = caster.actorId,
                statusId = 223244,
                statusDuration = 30,
                statusChance = 1,
            }))
        assert(#calls == 1 and calls[1][3] == 0)
        assert(#statusCalls == 2)
        assert(statusCalls[1][1] == 'removestatus' and statusCalls[1][2] == 223245)
        assert(statusCalls[2][1] == 'addstatus' and statusCalls[2][2] == 223244)
    end)

    it('Stone Throw deals its 50 potency on a hit and 0 on a miss', function()
        local actions, env = loadActions({ 0.10, 0.50, 99.0 })
        local module = loadCommand(env, 'scripts/actions/abilities/stone_throw.lua')
        local source, calls = makeSource()
        actions.run(module, source, makeTarget(), makeCommand(
            { commandType = env.bahamut.commandType.ABILITY, commandId = 22114, actionType = 1, basePotency = 50 }))
        assert(#calls == 1 and calls[1][3] == 50,
            'Stone Throw should deal 50, got ' .. tostring(calls[1] and calls[1][3]))

        actions, env = loadActions({ 0.99 })
        module = loadCommand(env, 'scripts/actions/abilities/stone_throw.lua')
        source, calls = makeSource()
        actions.run(module, source, makeTarget(), makeCommand(
            { commandType = env.bahamut.commandType.ABILITY, commandId = 22114, actionType = 1, basePotency = 50 }))
        assert(#calls == 1 and calls[1][3] == 0, 'a missed Stone Throw should push 0')
    end)

    it('Sleepga applies Sleep for 60 s', function()
        -- Resist tier roll lands, then the 0.9 status chance draws once.
        local actions, env = loadActions({ 0.99, 0.50 })
        local module = loadCommand(env, 'scripts/actions/spells/sleepga.lua')
        local source, calls = makeSource()
        local target, targetCalls = makeTarget()
        actions.run(module, source, target, makeCommand(
            {
                commandType = env.bahamut.commandType.SPELL,
                commandId = 27317,
                actionType = 4,
                aoeType = 1,
                aoeRange = 8,
                statusId = 228001,
                statusDuration = 60,
                statusChance = 0.9,
            }))
        assert(#calls == 1 and calls[1][3] == 0, 'Sleepga should push one 0 row')
        assert(#targetCalls == 1 and targetCalls[1][1] == 'addstatus' and
            targetCalls[1][2] == 228001 and targetCalls[1][5] == 60,
            'Sleepga should add Sleep for 60 s')
    end)

    -- The class rules reach the adapter through registered stages. These pin the
    -- numbers each stage produces for the rules the specs above do not reach.
    local function clearStage(rules, stage)
        local list = rules.stages[stage]
        for index = #list, 1, -1 do
            table.remove(list, index)
        end
    end

    it('walks an enmity stage in ascending order and leaves an empty stage alone', function()
        local function enmityAfter(prepare)
            local actions, env = loadActions({ 0.0 })
            prepare(env.bahamut.actionRules)
            local leaf =
            {
                onUseAbility = function(caster, victim, params, action, container)
                    action.enmity = 100
                    action.doActionNoDamage(caster, victim, params, container)
                end,
            }
            local target, calls = makeTarget()
            actions.run(leaf, makeSource(), target, makeCommand({ commandType = 2 }))
            for _, call in ipairs(calls) do
                if call[1] == 'enmity' then
                    return call[4]
                end
            end
        end

        assert(enmityAfter(function(rules)
            clearStage(rules, 'enmity')
            local registration = rules.begin('test/enmity')
            registration.add('enmity', 6, 'test.double', function(enmity) return enmity * 2 end)
            registration.add('enmity', 5, 'test.add', function(enmity) return enmity + 10 end)
            registration.commit()
        end) == 220, 'the add rule runs first: (100 + 10) * 2')
        assert(enmityAfter(function(rules) clearStage(rules, 'enmity') end) == 100,
            'an empty stage leaves the enmity unchanged')
    end)

    it('Brink of Death halves the level base of spell attack power before Cleric Stance scales it', function()
        local actions, env = loadActions({ 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5 })
        local held = {}
        local source = makeSource(
            {
                statusEffects =
                {
                    getStatusEffect = function(id) return held[id] end,
                },
            })
        local attackPower
        env.bahamut.combat.magicDamage.calculate = function(_, atk)
            attackPower = atk
            return 100
        end
        local stone = loadCommand(env, 'scripts/actions/spells/stone.lua')
        local function cast()
            actions.run(stone, source, makeTarget(), makeCommand(
                {
                    commandType = 3,
                    sourceLevel = 50,
                    sourceIntelligence = 200,
                    sourceAttackMagicPotency = 100,
                }))
            return attackPower
        end

        assert(cast() == 240 + 200 / 4 + 100, 'without a status the level base is whole')
        held[env.bahamut.statusEffect.BRINK_OF_DEATH] = {}
        assert(cast() == (240 + 200 / 4) * 0.5 + 100, 'Brink of Death halves the level and INT base only')
        held[env.bahamut.statusEffect.CLERIC_STANCE] = {}
        assert(cast() == ((240 + 200 / 4) * 0.5 + 100) * 1.2, 'Cleric Stance scales the halved power')
    end)

    it('Dark Seal adds magic accuracy as a spell starts and falls off with its wear-off text', function()
        local function cast(commandType, overrides)
            local actions, env = loadActions({})
            local seal = {}
            local source, _, removed = holdingSource(env.bahamut.statusEffect.DARK_SEAL2, seal, overrides)
            local command = makeCommand({ commandType = commandType, sourceMagicAccuracy = 100 })
            local seen = {}
            local leaf =
            {
                onMagicStart = function() seen.start = command.sourceMagicAccuracy end,
                onSpellCast = function() seen.finish = command.sourceMagicAccuracy end,
                onUseAbility = function() seen.finish = command.sourceMagicAccuracy end,
            }

            actions.run(leaf, source, makeTarget(), command)
            return seen, removed, seal
        end

        local seen, removed, seal = cast(3)
        assert(seen.start == 100 and seen.finish == 150, 'the spell finishes with 50 more accuracy')
        assert(#removed == 1 and removed[1][1] == seal and removed[1][2] == 30331, 'the seal wears off once')
        seen, removed = cast(3, { actorId = NPC_FLOOR + 5 })
        assert(seen.finish == 150 and #removed == 1, 'a mob holder spends it the same way')
        seen, removed = cast(2)
        assert(seen.finish == 100 and #removed == 0, 'an ability leaves the seal held')
    end)

    it('Siphon Mark confirms a cast without adding a status', function()
        local function apply(statusName)
            local actions, env = loadActions({})
            local leaf
            leaf =
            {
                onUseAbility = function(caster, victim, params, action, container)
                    leaf.result = action.tryStatus(caster, victim, params, container, true)
                end,
            }
            local target, calls = makeTarget()
            actions.run(leaf, makeSource(), target, makeCommand(
                { commandType = 2, statusId = env.bahamut.statusEffect[statusName], statusChance = 1 }))
            local added = false
            for _, call in ipairs(calls) do
                added = added or call[1] == 'addstatus'
            end

            return leaf.result, added
        end

        local result, added = apply('SIPHON_MARK')
        assert(result == true and not added, 'Siphon Mark lands and adds nothing')
        result, added = apply('POISON')
        assert(result == true and added, 'another status is added')
    end)

    it('adds a mob caster Blind infliction bonus to Blind only', function()
        local function lands(statusName)
            local actions, env = loadActions({ 0.0, 0.35 })
            local source = makeSource(
                {
                    actorId = NPC_FLOOR + 1,
                    getMod = function(id)
                        return id == env.bahamut.modifier.CHANCE_TO_INFLICT_BLIND and 10 or 0
                    end,
                })
            local target, calls = makeTarget(0x100)
            local leaf =
            {
                onUseAbility = function(caster, victim, params, action, container)
                    action.doActionNoDamage(caster, victim, params, container)
                    action.tryStatus(caster, victim, params, container, true)
                end,
            }
            actions.run(leaf, source, target, makeCommand(
                {
                    commandType = 2,
                    statusId = env.bahamut.statusEffect[statusName],
                    statusChance = 0.3,
                    sourceClassId = 23,
                    targetClassId = 23,
                }))
            for _, call in ipairs(calls) do
                if call[1] == 'addstatus' then
                    return true
                end
            end

            return false
        end

        assert(lands('BLIND'), '0.3 + 0.1 beats a 0.35 roll')
        assert(not lands('POISON'), '0.3 alone does not')
    end)

    it('judges Sleep, Sleepga and Repose on magic accuracy and other spells on enfeebling potency', function()
        local function lands(commandId)
            local actions, env = loadActions({ 0.60 })
            env.bahamut.combat.magicHitRate.rollResist = function() return 0 end
            local source = makeSource(
                {
                    getMod = function(id)
                        return id == env.bahamut.modifier.ENFEEBLING_MAGIC_POTENCY and -1000 or 0
                    end,
                })
            local target, calls = makeTarget(NPC_FLOOR + 2)
            local expected = env.bahamut.stats.expectedForLevel(23, 50)
            local leaf =
            {
                onSpellCast = function(caster, victim, params, action, container)
                    action.doActionNoDamage(caster, victim, params, container)
                    action.tryStatus(caster, victim, params, container, true)
                end,
            }
            actions.run(leaf, source, target, makeCommand(
                {
                    commandType = 3,
                    commandId = commandId,
                    statusId = 228001,
                    statusChance = 0.5,
                    sourceClassId = 23,
                    targetClassId = 23,
                    sourceLevel = 50,
                    targetLevel = 50,
                    sourceMagicAccuracy = expected.magic + expected.mind / 4 + 100,
                }))
            return #calls > 0
        end

        for _, id in ipairs({ 27306, 27317, 27352 }) do
            assert(lands(id), id .. ' should land on 100 extra magic accuracy: 0.5 * 1.4 = 0.7')
        end

        assert(not lands(27355), 'another spell reads the -1000 potency and bottoms at 0.05')
    end)

    it('lets each ailment resistance modifier lower its own status chance', function()
        local ailments =
        {
            'SLOW', 'PETRIFICATION', 'PARALYSIS', 'SILENCE', 'BLIND', 'POISON', 'STUN', 'SLEEP', 'BIND', 'HEAVY',
        }
        local function lands(statusName, resistedName, withHandleMods)
            local actions, env = loadActions({ 0.0, 0.40 })
            local modifier = env.bahamut.modifier[resistedName .. '_RESISTANCE']
            local target, calls = makeTarget(NPC_FLOOR + 2)
            local command = makeCommand(
                {
                    commandType = 2,
                    statusId = env.bahamut.statusEffect[statusName],
                    statusChance = 0.5,
                    sourceClassId = 23,
                    targetClassId = 23,
                })
            if withHandleMods then
                target.getMod = nil
                command.targetAilmentResistance = { [modifier - 72] = 100 }
            else
                target.getMod = function(id) return id == modifier and 100 or 0 end
            end

            local leaf =
            {
                onUseAbility = function(caster, victim, params, action, container)
                    action.doActionNoDamage(caster, victim, params, container)
                    action.tryStatus(caster, victim, params, container, true)
                end,
            }
            actions.run(leaf, makeSource(), target, command)
            for _, call in ipairs(calls) do
                if call[1] == 'addstatus' then
                    return true
                end
            end

            return false
        end

        for _, withHandleMods in ipairs({ false, true }) do
            for _, name in ipairs(ailments) do
                assert(not lands(name, name, withHandleMods), name .. ' resistance 100 leaves 0.3, below the 0.40 roll')
            end

            assert(lands('BLINDSIDE', 'SLOW', withHandleMods), 'a status with no resistance modifier is unaffected')
        end
    end)

    it('Excruciate adds its crit rating to a spell crit roll and is spent by the crit', function()
        local function cast(held)
            local actions, env = loadActions({ 0.5, 0.5, 0.5, 0.5, 0.5, 0.5 })
            local seen
            env.bahamut.combat.magicDamage.calculate = function() return 100 end
            env.bahamut.combat.criticalHitRate.calculate = function(_, _, options)
                seen = options.skillBonusCritRate
                return 100
            end
            local effect = { getTier = function() return 2 end, tickCount = 3 }
            local source, _, removed = holdingSource(
                env.bahamut.statusEffect.EXCRUCIATE, held and effect or nil)
            actions.run(loadCommand(env, 'scripts/actions/spells/stone.lua'), source, makeTarget(),
                makeCommand({ commandType = 3 }))
            return seen, removed, effect
        end

        local seen, removed, effect = cast(true)
        assert(seen == 150, 'tier 2 adds 50 per tick for three ticks, got ' .. tostring(seen))
        assert(#removed == 1 and removed[1][1] == effect and removed[1][2] == 30331,
            'the crit spends Excruciate with its wear-off text')
        seen, removed = cast(false)
        assert(seen == 0 and #removed == 0, 'without Excruciate the roll and the status are untouched')
    end)

    it('gives Curaga the caster crit ramp rating', function()
        local _, env = loadActions({})
        local effect = { getTier = function() return 1 end, tickCount = 4 }
        local source = holdingSource(env.bahamut.statusEffect.EXCRUCIATE, effect)
        local cast = env.bahamut.jobUtils.whiteMage.buildCuragaCast(
            source, makeCommand({ commandType = 3, commandId = 27348 }))
        assert(cast.excruciate == 100, 'four tier 1 ticks add 100, got ' .. tostring(cast.excruciate))
        assert(env.bahamut.actions.critRampRating(makeSource()) == 0, 'no effect adds nothing')
    end)

    it('Mighty Strikes reads the status only for a Marauder', function()
        local actions, env = loadActions({})
        local reads = 0
        local caster =
        {
            statusEffects =
            {
                getStatusEffect = function(id)
                    reads = reads + 1
                    return id == env.bahamut.statusEffect.MIGHTY_STRIKES and {} or nil
                end,
            },
        }
        assert(not actions.guaranteedCrit(caster, { sourceClassId = 3 }) and reads == 0,
            'another class never reads the status')
        assert(actions.guaranteedCrit(caster, { sourceClassId = 4 }) and reads == 1,
            'a Marauder holder is guaranteed a crit after one read')
    end)

    it('Dark Seal follows the command type read before the start hook', function()
        local actions, env = loadActions({})
        local seal = {}
        local source, _, removed = holdingSource(env.bahamut.statusEffect.DARK_SEAL2, seal)
        local command = makeCommand({ commandType = 3, sourceMagicAccuracy = 100 })
        local leaf =
        {
            onMagicStart = function() command.commandType = 2 end,
            onUseAbility = function() end,
            onSpellCast = function() end,
        }
        actions.run(leaf, source, makeTarget(), command)
        assert(command.sourceMagicAccuracy == 150 and #removed == 1,
            'the seal is spent by the type the command started with')
    end)

    it('resolves the registry helpers through the registry at each call', function()
        local actions, env = loadActions({})
        local calls = 0
        local rules = env.bahamut.actionRules
        local original = rules.num
        rules.num = function(value, fallback)
            calls = calls + 1
            return original(value, fallback)
        end
        actions.guaranteedCrit({ statusEffects = {} }, {})
        assert(calls > 0, 'the adapter should use the helper now in the registry')
    end)

    it('reads the ailment resistance modifier from the current enum on each roll', function()
        local function lands(removeModifier)
            local actions, env = loadActions({ 0.0, 0.40 })
            if removeModifier then
                env.bahamut.modifier.POISON_RESISTANCE = nil
            end

            local target, calls = makeTarget(NPC_FLOOR + 2)
            target.getMod = function() return 100 end
            local leaf =
            {
                onUseAbility = function(caster, victim, params, action, container)
                    action.doActionNoDamage(caster, victim, params, container)
                    action.tryStatus(caster, victim, params, container, true)
                end,
            }
            actions.run(leaf, makeSource(), target, makeCommand(
                {
                    commandType = 2,
                    statusId = env.bahamut.statusEffect.POISON,
                    statusChance = 0.5,
                    sourceClassId = 23,
                    targetClassId = 23,
                }))
            for _, call in ipairs(calls) do
                if call[1] == 'addstatus' then
                    return true
                end
            end

            return false
        end

        assert(not lands(false), 'the live modifier resists the status')
        assert(lands(true), 'a modifier the enum lacks resists nothing')
    end)
end)
