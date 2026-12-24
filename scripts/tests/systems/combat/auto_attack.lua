-----------------------------------
-- Spec: Auto Attack
-----------------------------------

describe('auto attack end-to-end', function()
    local targetActorId = 0x100A0001
    local swingIntervalMs = 3000

    it('emits a wire packet per swing interval and stops on disengage', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(0x100)
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        -- The target must be a live mob: the tick disengages a target
        -- that resolves to nothing instead of swinging at it forever.
        app:registerMob(
            {
                actorId = targetActorId,
                classId = 2205403,
                hp = 1000,
                hpMax = 1000,
            })

        local engageResult = player:engage(targetActorId)
        assert(engageResult.succeeded,
            'engage should succeed (error=' .. engageResult.errorName .. ')')

        local firstSwing = player:advanceActionTick(swingIntervalMs)
        assert(firstSwing.succeeded,
            'first swing tick should succeed (error=' .. firstSwing.errorName .. ')')
        assert(#firstSwing.clientSends >= 1,
            'first swing should emit at least one wire packet (got '
            .. tostring(#firstSwing.clientSends) .. ')')

        local secondSwing = player:advanceActionTick(swingIntervalMs)
        assert(secondSwing.succeeded,
            'second swing tick should succeed (error=' .. secondSwing.errorName .. ')')
        assert(#secondSwing.clientSends >= 1,
            'second swing should emit at least one wire packet (got '
            .. tostring(#secondSwing.clientSends) .. ')')

        local disengageResult = player:disengage()
        assert(disengageResult.succeeded,
            'disengage should succeed (error=' .. disengageResult.errorName .. ')')

        local idleTick = player:advanceActionTick(swingIntervalMs)
        assert(idleTick.succeeded,
            'idle tick should succeed (error=' .. idleTick.errorName .. ')')
        assert(#idleTick.clientSends == 0,
            'idle tick should emit zero wire packets (got '
            .. tostring(#idleTick.clientSends) .. ')')

        local reengageResult = player:engage(targetActorId)
        assert(reengageResult.succeeded,
            're-engage should succeed (error=' .. reengageResult.errorName .. ')')

        local resumeSwing = player:advanceActionTick(swingIntervalMs)
        assert(resumeSwing.succeeded,
            'resume swing should succeed (error=' .. resumeSwing.errorName .. ')')
        assert(#resumeSwing.clientSends >= 1,
            'resume swing should emit at least one wire packet (got '
            .. tostring(#resumeSwing.clientSends) .. ')')
    end)
end)

describe('auto attack onBattleCommand damage formula', function()
    local targetActorId = 0x100A0001
    local marauderClassId = 4      -- scripts/globals/player.lua: state_mainSkill 4 = MRD
    local mightyStrikesId = 223252 -- scripts/enum/status_effect.lua MIGHTY_STRIKES
    local hitCountModifier = 119   -- scripts/enum/modifier.lua HIT_COUNT
    local level1 = 1

    -- Player accuracy and evasion use the attack-base curve; mobs use
    -- 14 + 4 per level evasion. The
    -- dispatched STR is the expected value for the class so the stat ratio is 1.
    local function expectedAccuracy(level)
        local expected = bahamut.stats.expectedForLevel(0, level)
        return expected.attack - expected.strength * 2 / 3
    end

    local function expectedStrength(classId, level)
        return bahamut.stats.expectedForLevel(classId, level).strength
    end

    local function makeMockMath(queue)
        local mockMath = {}
        for name, value in pairs(math) do
            mockMath[name] = value
        end

        local callIndex = 0
        mockMath.random = function()
            callIndex = callIndex + 1
            local value = queue[callIndex]
            assert(value ~= nil, 'mock math.random exhausted at call ' .. callIndex)
            return value
        end
        return mockMath
    end

    local function loadAutoAttackCommand(queue, settingsMap)
        local chunk, err = loadfile('scripts/actions/auto_attack.lua')
        assert(chunk, 'failed to load auto_attack.lua: ' .. tostring(err))
        local env = { math = makeMockMath(queue) }
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'print', 'assert',
                'setmetatable', 'getmetatable', 'unpack',
            }) do
            env[name] = _G[name]
        end

        if settingsMap ~= nil then
            env.bahamut = { settings = { main = settingsMap } }
        end

        env.bahamut = env.bahamut or {}
        env.bahamut.classId = bahamut.classId
        env.bahamut.stats = bahamut.stats
        env._G = env
        for _, path in ipairs({ 'scripts/enum/modifier.lua', 'scripts/enum/status_effect.lua', 'scripts/enum/element.lua' }) do
            local enumChunk, enumErr = loadfile(path)
            assert(enumChunk, 'failed to load ' .. path .. ': ' .. tostring(enumErr))
            setfenv(enumChunk, env)
            enumChunk()
        end

        -- The combat files require their shared helpers; load them into this env.
        env.require = function(name)
            local helper, helperErr = loadfile('scripts/' .. name .. '.lua')
            assert(helper, 'failed to loadfile ' .. name .. ': ' .. tostring(helperErr))
            setfenv(helper, env)
            return helper()
        end

        for _, path in ipairs(
            {
                'scripts/combat/physical_hit_rate.lua',
                'scripts/combat/physical_damage.lua',
                'scripts/combat/critical_hit_rate.lua',
                'scripts/combat/parry_block.lua',
            }) do
            local combatChunk, combatErr = loadfile(path)
            assert(combatChunk, 'failed to load ' .. path .. ': ' .. tostring(combatErr))
            setfenv(combatChunk, env)
            combatChunk()
        end

        dofile('scripts/tests/helpers/action_owners.lua').load(function(path)
            local ownerChunk, ownerErr = loadfile(path)
            assert(ownerChunk, 'failed to load ' .. path .. ': ' .. tostring(ownerErr))
            setfenv(ownerChunk, env)
            return ownerChunk()
        end)

        setfenv(chunk, env)
        local command = chunk()
        local wrapped = {}
        for key, value in pairs(command) do
            wrapped[key] = value
        end

        -- The runtime dispatch carries the attacker class and attributes; a
        -- spec fills what it does not name with the expected values for the class.
        function wrapped.onBattleCommand(source, target, request)
            local parameters = source.charaWork.parameterSave
            local expected = bahamut.stats.expectedForLevel(
                parameters.state_mainSkill[0], parameters.state_mainSkillLevel)
            local defaults =
            {
                sourceClassId = parameters.state_mainSkill[0],
                sourceLevel = parameters.state_mainSkillLevel,
                sourceStrength = expected.strength,
                sourceVitality = expected.vitality,
                sourceDexterity = expected.dexterity,
                sourceIntelligence = expected.intelligence,
                sourceMind = expected.mind,
                sourcePiety = expected.piety,
            }
            for key, value in pairs(defaults) do
                if request[key] == nil then
                    request[key] = value
                end
            end

            return command.onBattleCommand(source, target, request)
        end

        wrapped.raw = command
        return wrapped
    end

    -- options.hitCount is the HIT_COUNT modifier and options.held maps a
    -- held status id to its effect.
    local function makePlayerSource(classId, level, options)
        options = options or {}
        local calls = {}
        local source =
        {
            charaWork =
            {
                parameterSave =
                {
                    state_mainSkill = { [0] = classId },
                    state_mainSkillLevel = level,
                },
            },
            getMod = function(modifierId)
                if modifierId == hitCountModifier then
                    return options.hitCount or 0
                end

                return 0
            end,
            statusEffects =
            {
                getStatusEffect = function(statusId)
                    return options.held ~= nil and options.held[statusId] or nil
                end,
            },
            pushActionResult = function(_self, resultActorId, amount, crit)
                table.insert(calls, { targetActorId = resultActorId, amount = amount, crit = crit })
            end,
        }
        return source, calls
    end

    it('deals stat-driven damage on a hit (level 1 marauder: expected STR, ratio 1)', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(#calls == 1, 'onBattleCommand should push exactly one action result')
        assert(calls[1].targetActorId == targetActorId,
            'onBattleCommand should target the passed-in target actor')
        assert(calls[1].amount == 11,
            'level 1 marauder non-crit hit should deal 11, got '
            .. tostring(calls[1].amount))
        assert(calls[1].crit == 0, 'a plain hit should push crit 0')
    end)

    it('uses each Fists stance element for mob affinity', function()
        local cases =
        {
            { id = 223209, index = 1 },
            { id = 223211, index = 3 },
            { id = 223210, index = 4 },
        }
        for _, stance in ipairs(cases) do
            local function swing(affinity, mob, roll)
                local command = loadAutoAttackCommand(roll or { 0.10, 0.5, 0.5 })
                local source, calls = makePlayerSource(marauderClassId, level1,
                    { held = { [stance.id] = {} } })
                local affinities = { 1, 1, 1, 1, 1, 1 }
                affinities[stance.index] = affinity
                command.onBattleCommand(source, { actorId = mob and 0x40000001 or targetActorId },
                    {
                        sourceAccuracy = expectedAccuracy(level1),
                        targetEvasion = 0,
                        targetDefense = 0,
                        targetVitality = 0,
                        targetElementalAffinity = affinities,
                    })
                return calls[1].amount
            end
            -- Raw 1.6 * 7 = 11.2: affinity truncates before the final hit rounding.
            assert(swing(0.5, true) == 5)
            assert(swing(2, true) == 22)
            assert(swing(0, true) == 1, 'affinity must preserve the minimum hit')
            assert(swing(0, false) == 11, 'player targets have neutral affinity')
            assert(swing(2, true, { 0.99 }) == 0, 'affinity must not turn a miss into a hit')
        end
    end)

    it('swings once more for each HIT_COUNT point, rolling every hit on its own', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5, 0.10, 0.5, 0.5, 0.96 })
        local source, calls = makePlayerSource(marauderClassId, level1, { hitCount = 2 })

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(#calls == 3, 'a HIT_COUNT of 2 should swing three times, got ' .. #calls)
        assert(calls[1].amount == 11 and calls[2].amount == 11,
            'the first two swings should land')
        assert(calls[3].amount == 0, 'the third swing should miss on its own roll')
    end)

    it('adds weapon frequency before supplemental kicks', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5, 0.96, 0.10, 0.5, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1, { hitCount = 1 })
        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceWeaponFrequency = 2,
                targetDefense = 0,
                targetVitality = 0,
            })
        assert(#calls == 3, 'frequency 2 plus one kick must emit three rows')
        assert(calls[1].amount == 11 and calls[2].amount == 0 and calls[3].amount == 11,
            'each fist and the kick must roll independently')
    end)

    it('selects notorious tuning while retaining the resolved weapon multiplier', function()
        local function swing(notorious, poolMultiplier)
            local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 },
                { MOB_AUTO_ATTACK_MULT = 1, NM_AUTO_ATTACK_MULT = 2 })
            local source, calls = makePlayerSource(marauderClassId, level1)
            command.raw.onMobBattleCommand(source, { actorId = 0x40000001 },
                {
                    sourceAccuracy = 1000,
                    targetEvasion = 0,
                    sourceLevel = 1,
                    targetLevel = 1,
                    sourceIsNotorious = notorious and 1 or 0,
                    sourceCombatDamageMultiplier = poolMultiplier,
                    sourceWeaponDelayMs = 3000,
                    targetDefense = 0,
                    targetVitality = 0,
                })
            return calls[1].amount
        end
        -- 1.6 * (7 + 1) * pool 3 = 38.4; NM x2 = 76.8, rounded half up.
        assert(swing(false, 3) == 38, 'normal mobs must use their own tuning')
        assert(swing(true, 3) == 77, 'notorious tuning must scale the resolved pool weapon')
        assert(swing(true, 1) == 26, 'the pool weapon multiplier must remain effective')
    end)

    it('Mighty Strikes makes a Marauder auto-attack crit once it hits', function()
        local held = { [mightyStrikesId] = {} }
        local command = loadAutoAttackCommand({ 0.10, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1, { held = held })

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount == 14 and calls[1].crit == 1,
            'a held Mighty Strikes should force a crit, got ' .. tostring(calls[1].amount))

        local missCommand = loadAutoAttackCommand({ 0.96 })
        local missSource, missCalls = makePlayerSource(marauderClassId, level1, { held = held })
        missCommand.onBattleCommand(missSource, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })
        assert(missCalls[1].amount == 0 and missCalls[1].crit == 0,
            'a forced crit should not turn a miss into a hit')
    end)

    it('Mighty Strikes leaves other classes to the normal crit roll', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makePlayerSource(bahamut.classId.GLA, level1,
            { held = { [mightyStrikesId] = {} } })

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(bahamut.classId.GLA, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].crit == 0, 'a non-Marauder should not be forced to crit')
    end)

    it('pushes amount 0 on a miss without rolling dev or crit', function()
        local command = loadAutoAttackCommand({ 0.96 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(#calls == 1, 'onBattleCommand should push exactly one action result')
        assert(calls[1].amount == 0,
            'a missed swing should push amount 0, got ' .. tostring(calls[1].amount))
    end)

    it('uses the hit-rate threshold before rolling damage', function()
        local command = loadAutoAttackCommand({ 0.95, 0.5, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(
            source,
            { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount == 0,
            'a roll at the 95 percent threshold should miss')
    end)

    it('accepts a roll immediately below the hit-rate threshold', function()
        local command = loadAutoAttackCommand({ 0.949, 0.5, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(
            source,
            { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount == 11,
            'a roll below the 95 percent threshold should hit')
    end)

    it('a crit multiplies the base hit by the even-level 1.21 bonus', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.05 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount == 14,
            'a crit should multiply the base hit by 1.21, got '
            .. tostring(calls[1].amount))
        assert(calls[1].crit == 1, 'a crit should push the crit flag')
    end)

    it('crits from dispatched crit ratings above the base rate', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.15 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
                sourceCritRating = 100,
                targetCritEvasion = 0,
            })

        assert(calls[1].amount == 14,
            'a 15 percent roll should crit at a 23.5 percent rating rate, got '
            .. tostring(calls[1].amount))
    end)

    it('passes the defender level into the hit roll', function()
        local swing =
        {
            sourceAccuracy = expectedAccuracy(27),
            targetEvasion = 134,
            sourceStrength = expectedStrength(bahamut.classId.GLA, 27),
            targetLevel = 30,
            targetDefense = 0,
            targetVitality = 0,
        }
        local hit = loadAutoAttackCommand({ 0.90, 0.5, 0.5 })
        local hitSource, hitCalls = makePlayerSource(bahamut.classId.GLA, 27)
        hit.onBattleCommand(hitSource, { actorId = 0x40000001 }, swing)
        assert(hitCalls[1].amount > 0, 'a 90 roll should hit a +3 mob at 90.5 percent')

        local miss = loadAutoAttackCommand({ 0.91 })
        local missSource, missCalls = makePlayerSource(bahamut.classId.GLA, 27)
        miss.onBattleCommand(missSource, { actorId = 0x40000001 }, swing)
        assert(missCalls[1].amount == 0, 'a 91 roll should miss a +3 mob at 90.5 percent')
    end)

    it('never draws parry or block for a player swing', function()
        local command = loadAutoAttackCommand({ 0.10, 0.01, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = 0x40000001 },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount == 10 and calls[1].crit == 0,
            'a player swing should roll only hit, variance and crit, got '
            .. tostring(calls[1].amount) .. ' flag ' .. tostring(calls[1].crit))
    end)

    it('uses weapon damage power when the dispatch provides it', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                sourceWeaponDamagePower = 15,
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount == 24,
            'a weapon damage power of 15 should produce 24 damage, got '
            .. tostring(calls[1].amount))
    end)

    it('gives a broken weapon no weapon damage instead of the fallback', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                sourceWeaponDamagePower = 0,
                sourceWeaponDisabled = 1,
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount <= 1, 'broken weapon dealt ' .. tostring(calls[1].amount))
    end)

    it('applies defender DEF and VIT after the hit variance draw', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 5,
                targetVitality = 10,
            })

        assert(calls[1].amount == 10,
            '5 DEF and 10 VIT should mitigate the level 1 marauder anchor to 10, got '
            .. tostring(calls[1].amount))
    end)

    it('mitigates autos with the weaponskill level-aware path', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 2,
                targetVitality = 2,
                targetLevel = 3,
            })

        local physicalDamage = assert(loadfile('scripts/combat/physical_damage.lua'))()
        local raw = physicalDamage.autoAttackRaw(
            7, 3, physicalDamage.statRatio(expectedStrength(marauderClassId, level1), 53, 0, level1), physicalDamage.levelFactor(level1, 3))
        local expected = math.floor(physicalDamage.defend(raw, 2, 2, level1, 3, false) + 0.5)
        assert(calls[1].amount == expected,
            'an auto at +2 should match weaponskill mitigation ' .. tostring(expected)
            .. ', got ' .. tostring(calls[1].amount))
    end)

    it('scales player auto-attack potency from map settings', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 }, { PLAYER_AUTO_ATTACK_MULT = 2.0 })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount == 22,
            'doubled player potency should deal 22, got '
            .. tostring(calls[1].amount))
    end)

    it('ignores malformed potency settings', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 }, { PLAYER_AUTO_ATTACK_MULT = 'banana' })
        local source, calls = makePlayerSource(marauderClassId, level1)

        command.onBattleCommand(source, { actorId = targetActorId },
            {
                sourceAccuracy = expectedAccuracy(level1),
                targetEvasion = 53,
                sourceStrength = expectedStrength(marauderClassId, level1),
                targetDefense = 0,
                targetVitality = 0,
            })

        assert(calls[1].amount == 11,
            'a malformed potency should fall back to 11, got '
            .. tostring(calls[1].amount))
    end)

    it('dispatched STR, attack, weapon and delay drive the GLA auto anchor', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makePlayerSource(bahamut.classId.GLA, 27)

        -- A09: Lv27 GLA autos on a Lv30 mob, normal 18-23 with the dense core 18-22.
        command.onBattleCommand(source, { actorId = 0x40000001 },
            {
                sourceAccuracy = expectedAccuracy(27) + 40,
                targetEvasion = 134,
                sourceStrength = expectedStrength(bahamut.classId.GLA, 27),
                sourceAttack = expectedAccuracy(27),
                sourceWeaponDamagePower = 23,
                sourceWeaponDelayMs = 2500,
                targetLevel = 30,
                targetDefense = 136,
                targetVitality = 108,
            })

        assert(calls[1].amount == 20,
            'a Lv27 GLA median auto on an expected Lv30 mob should deal 20, got '
            .. tostring(calls[1].amount))
    end)

    it('leaves bow ammunition damage out of an auto attack', function()
        local function swing(ammoDamagePower)
            local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
            local source, calls = makePlayerSource(bahamut.classId.GLA, 27)
            command.onBattleCommand(source, { actorId = 0x40000001 },
                {
                    sourceAccuracy = expectedAccuracy(27) + 40,
                    targetEvasion = 134,
                    sourceStrength = expectedStrength(bahamut.classId.GLA, 27),
                    sourceAttack = expectedAccuracy(27),
                    sourceWeaponDamagePower = 23,
                    sourceWeaponAmmoDamagePower = ammoDamagePower,
                    sourceWeaponDelayMs = 2500,
                    targetLevel = 30,
                    targetDefense = 136,
                    targetVitality = 108,
                })
            return calls[1].amount
        end

        assert(swing(56) == swing(0), 'bow ammunition should not change an auto attack')
    end)

    it('fails loudly when the dispatch omits an attacker stat', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 }).raw
        local source = makePlayerSource(marauderClassId, level1)
        local ok, err = pcall(command.onBattleCommand, source, { actorId = targetActorId },
            { sourceAccuracy = 53, targetEvasion = 53, sourceLevel = level1 })
        assert(not ok and tostring(err):find('missing sourceStrength', 1, true),
            'a swing without sourceStrength should fail, got ' .. tostring(err))
    end)

    it('level 1 marauder swings stay within the model band', function()
        local randomQueue = {}
        for _ = 1, 1000 do
            table.insert(randomQueue, math.random())
        end

        local command = loadAutoAttackCommand(randomQueue)

        for _ = 1, 200 do
            local source, calls = makePlayerSource(marauderClassId, level1)
            command.onBattleCommand(source, { actorId = targetActorId },
                {
                    sourceAccuracy = expectedAccuracy(level1),
                    targetEvasion = 53,
                    sourceStrength = expectedStrength(marauderClassId, level1),
                    targetDefense = 0,
                    targetVitality = 0,
                })
            local amount = calls[1].amount
            assert(amount == 0 or (amount >= 10 and amount <= 16),
                'level 1 marauder swing should miss (0) or land within '
                .. '[10, 16], got ' .. tostring(amount))
        end
    end)
end)

describe('spinning heel effect', function()
    it('adds and removes one HIT_COUNT point instead of fixed values', function()
        local chunk, err = loadfile('scripts/effects/spinning_heel.lua')
        assert(chunk, 'failed to load spinning_heel.lua: ' .. tostring(err))
        local env = { bahamut = {} }
        local enumChunk, enumErr = loadfile('scripts/enum/modifier.lua')
        assert(enumChunk, 'failed to load modifier.lua: ' .. tostring(enumErr))
        setfenv(enumChunk, env)
        enumChunk()
        setfenv(chunk, env)
        local effect = chunk()

        local calls = {}
        local owner =
        {
            addMod = function(modifierId, value)
                table.insert(calls, { 'add', modifierId, value })
            end,
            subtractMod = function(modifierId, value)
                table.insert(calls, { 'subtract', modifierId, value })
            end,
            setMod = function()
                error('Spinning Heel must not set an absolute HIT_COUNT')
            end,
        }

        effect.onGain(owner, nil, nil)
        effect.onLose(owner, nil, nil)

        assert(#calls == 2, 'one add and one subtract expected, got ' .. #calls)
        assert(calls[1][1] == 'add' and calls[1][2] == env.bahamut.modifier.HIT_COUNT and calls[1][3] == 1,
            'onGain should add 1 HIT_COUNT')
        assert(calls[2][1] == 'subtract' and calls[2][2] == env.bahamut.modifier.HIT_COUNT and calls[2][3] == 1,
            'onLose should subtract 1 HIT_COUNT')
    end)
end)
