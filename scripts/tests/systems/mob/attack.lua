-----------------------------------
-- Spec: Mob Attack
-----------------------------------

describe('Engaged mob swings via BattleCommandStateMachine', function()
    local combatDelayMs = 4200
    local mobId = 7001
    local attackerSessionId = 0x100
    local classId = 1003
    local homeX = 0.000
    local homeY = 0.000
    local homeZ = 0.000

    local function setupEngagedMob()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(attackerSessionId)
        local loginResult = player:login()
        assert(loginResult.succeeded,
            'pre-test login should succeed (error=' .. loginResult.errorName .. ')')

        app:registerMob(
            {
                actorId = mobId,
                classId = classId,
                homeX = homeX,
                homeY = homeY,
                homeZ = homeZ,
                roamRadius = 0.0,
                combatDelayMs = combatDelayMs,
                hp = 500,
                hpMax = 500,
            })

        app:damageMob(mobId, attackerSessionId, 50)
        app:advanceMobTick(0)
        assert(app:mobAIState(mobId) == 'Engaged',
            'mob should be Engaged after damage + first tick (got '
            .. tostring(app:mobAIState(mobId)) .. ')')
        return app
    end

    it('engaged mob emits a CommandResult wire packet after the swing interval', function()
        local app = setupEngagedMob()

        local sends = app:advanceMobTickAt(mobId, combatDelayMs)
        assert(sends >= 1,
            'engaged mob should emit at least 1 wire packet after the swing interval (got '
            .. tostring(sends) .. ')')
    end)

    it('engaged mob does not swing before the cooldown elapses', function()
        local app = setupEngagedMob()

        local early = app:advanceMobTickAt(mobId, combatDelayMs - 1)
        assert(early == 0,
            'engaged mob should not emit a wire packet before the cooldown elapses (got '
            .. tostring(early) .. ')')
    end)

    it('engaged mob swings repeatedly at the swing interval', function()
        local app = setupEngagedMob()

        local firstSwing = app:advanceMobTickAt(mobId, combatDelayMs)
        local sameTick = app:advanceMobTickAt(mobId, combatDelayMs + 100)
        local secondSwing = app:advanceMobTickAt(mobId, combatDelayMs * 2 + 100)

        assert(firstSwing >= 1, 'first swing should emit at least 1 wire packet')
        assert(sameTick == 0, 'no second swing within the same cooldown window')
        assert(secondSwing >= 1, 'second swing should emit after another cooldown elapses')
    end)
end)

describe('default mob skill callbacks', function()
    it('dispatches through the shared action runner', function()
        local chunk = assert(loadfile('scripts/actions/mobskills/default.lua'))
        local calls = {}
        local env =
        {
            bahamut =
            {
                actions =
                {
                    run = function(leaf, source, target, request)
                        calls[1] = { leaf, source, target, request }
                    end,
                },
            },
        }
        setfenv(chunk, env)
        local command = dofile('scripts/tests/helpers/action_leaf_defaults.lua').install(
            'actions/mobskills/default', chunk(), env.bahamut)
        local source, target, request = {}, {}, { commandType = 4 }
        command.onMobBattleCommand(source, target, request)
        assert(calls[1][1] == command and calls[1][2] == source and
            calls[1][3] == target and calls[1][4] == request)
        assert(type(command.onMobWeaponSkill) == 'function')
    end)

    it('uses potency and status metadata in the mob finish callback', function()
        local env = { bahamut = {} }
        local enum = assert(loadfile('scripts/enum/action.lua'))
        setfenv(enum, env)
        enum()
        local chunk = assert(loadfile('scripts/actions/mobskills/default.lua'))
        setfenv(chunk, env)
        local command = chunk()
        local damage, status, noDamage = 0, 0, 0
        local action =
        {
            doAction = function() damage = damage + 1 end,
            doActionNoDamage = function() noDamage = noDamage + 1 end,
            tryStatus = function() status = status + 1 end,
        }
        command.onMobWeaponSkill({}, {}, { actionType = 1, basePotency = 42 }, action, {})
        assert(action.amount == 42 and damage == 1 and status == 1)
        command.onMobWeaponSkill({}, {}, { actionType = 4 }, action, {})
        assert(noDamage == 1 and damage == 1 and status == 2)
    end)

    it('runs a status type row through the action runner without damage', function()
        local function run(statusId, roll)
            local env = setmetatable(
                { bahamut = {}, math = setmetatable({ random = function() return roll end }, { __index = math }) },
                { __index = _G })
            local function load(path)
                local chunk = assert(loadfile(path))
                setfenv(chunk, env)
                return chunk()
            end

            local loaded = {}
            env.require = function(name)
                loaded[name] = loaded[name] or load('scripts/' .. name .. '.lua') or true
                return loaded[name]
            end
            for _, name in ipairs({ 'class_name', 'action', 'hit', 'modifier', 'status_effect', 'trait', 'item' }) do
                load('scripts/enum/' .. name .. '.lua')
            end

            dofile('scripts/tests/helpers/action_owners.lua').load(load)
            load('scripts/tests/helpers/expected_stats.lua')
            load('scripts/combat/physical_hit_rate.lua')

            local rows, statuses = {}, {}
            local source =
            {
                actorId = 0x40001001,
                isPlayer = false,
                pushActionResult = function(_self, _targetActorId, amount)
                    rows[#rows + 1] = amount
                end,
            }
            local target =
            {
                actorId = 0x100,
                statusEffects =
                {
                    addStatusEffect = function(id)
                        statuses[#statuses + 1] = id
                    end,
                },
            }
            env.bahamut.actions.run(load('scripts/actions/mobskills/default.lua'), source, target,
                {
                    commandType = env.bahamut.commandType.WEAPONSKILL,
                    actionType = env.bahamut.actionType.STATUS,
                    basePotency = 100,
                    statusId = statusId,
                    statusDuration = 30,
                    statusChance = 1,
                    sourceLevel = 30,
                    targetLevel = 30,
                })
            return rows, statuses
        end

        for _, case in ipairs(
            {
                { status = 0,      roll = 0.10, added = 0 },
                { status = 0,      roll = 0.99, added = 0 },
                { status = 223004, roll = 0.10, added = 1 },
                { status = 223004, roll = 0.99, added = 0 },
            }) do
            local rows, statuses = run(case.status, case.roll)
            assert(#rows == 1 and rows[1] == 0)
            assert(#statuses == case.added and statuses[1] == (case.added == 1 and case.status or nil))
        end
    end)
end)

describe('auto attack onMobBattleCommand damage formula', function()
    local playerActorId = 0x100   -- below script_actor_lookup.cpp's 0x40000000 NPC floor
    local mobActorId = 0x40C00008 -- at/above script_actor_lookup.cpp's 0x40000000 NPC floor (kind 4 << 28)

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

        setfenv(chunk, env)
        return chunk()
    end

    local function makeMobSource()
        local calls = {}
        local source =
        {
            pushActionResult = function(_self, targetActorId, amount, flag)
                table.insert(calls, { targetActorId = targetActorId, amount = amount, flag = flag })
            end,
        }
        return source, calls
    end

    it('mob-vs-player Lv1 base is 15.4 (hitRoll hit, no defense, no crit)', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5, 0.5 })
        local source, calls = makeMobSource()

        command.onMobBattleCommand(source, { actorId = playerActorId },
            { sourceAccuracy = 100, targetEvasion = 100, targetDefense = 0, targetVitality = 0 })

        assert(calls[1].amount == 15,
            'mob-vs-player non-crit hit should deal 15, got ' .. tostring(calls[1].amount))
    end)

    it('ally-vs-mob uses the same weapon base (hitRoll hit, no crit)', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makeMobSource()

        command.onMobBattleCommand(source, { actorId = mobActorId },
            { sourceAccuracy = 100, targetEvasion = 100, targetDefense = 0, targetVitality = 0 })

        assert(calls[1].amount == 15,
            'ally-vs-mob non-crit hit should deal 15, got ' .. tostring(calls[1].amount))
    end)

    it('pushes amount 0 on a miss without rolling dev or crit', function()
        local command = loadAutoAttackCommand({ 0.999 })
        local source, calls = makeMobSource()

        command.onMobBattleCommand(source, { actorId = playerActorId },
            { sourceAccuracy = 100, targetEvasion = 100, targetDefense = 0, targetVitality = 0 })

        assert(calls[1].amount == 0,
            'a missed swing should push amount 0, got ' .. tostring(calls[1].amount))
    end)

    it('an ally crit reaches 15.4*1.21=19', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.01 })
        local source, calls = makeMobSource()

        command.onMobBattleCommand(source, { actorId = mobActorId },
            { sourceAccuracy = 100, targetEvasion = 100, targetDefense = 0, targetVitality = 0 })

        assert(calls[1].amount == 19,
            'an even-level ally crit should deal 19, got ' .. tostring(calls[1].amount))
        assert(calls[1].flag == 1, 'a mob defender should never parry or block')
    end)

    it('a parried swing keeps half its damage and cannot crit', function()
        local command = loadAutoAttackCommand({ 0.10, 0.05, 0.5 })
        local source, calls = makeMobSource()

        command.onMobBattleCommand(source, { actorId = playerActorId },
            { sourceAccuracy = 100, targetEvasion = 100, targetDefense = 0, targetVitality = 0 })

        assert(calls[1].amount == 8 and calls[1].flag == 3,
            'a parried Lv1 swing should deal 8 with the parry code, got '
            .. tostring(calls[1].amount) .. ' flag ' .. tostring(calls[1].flag))
    end)

    it('a shielded defender blocks and BLOCK deepens the block cut', function()
        local command = loadAutoAttackCommand({ 0.10, 0.20, 0.5 })
        local source, calls = makeMobSource()

        command.onMobBattleCommand(source, { actorId = playerActorId },
            {
                sourceAccuracy = 100,
                targetEvasion = 100,
                targetDefense = 0,
                targetVitality = 0,
                targetCanBlock = 1,
                targetBlockRate = 31,
                targetBlock = 10,
            })

        assert(calls[1].amount == 8 and calls[1].flag == 2,
            'a blocked Lv1 swing with BLOCK 10 should lose 47 percent and deal 8 with the block code, got '
            .. tostring(calls[1].amount) .. ' flag ' .. tostring(calls[1].flag))
    end)

    it('a rear swing never draws parry or block', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5 })
        local source, calls = makeMobSource()

        command.onMobBattleCommand(source, { actorId = playerActorId },
            { sourceAccuracy = 100, targetEvasion = 100, targetDefense = 0, targetVitality = 0, hitDirection = 4 })

        assert(calls[1].amount == 15 and calls[1].flag == 0,
            'a rear Lv1 swing should deal 15 undefended, got '
            .. tostring(calls[1].amount) .. ' flag ' .. tostring(calls[1].flag))
    end)

    it('scales mob auto-attack potency from map settings', function()
        local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5, 0.5 }, { MOB_AUTO_ATTACK_MULT = 0.5 })
        local source, calls = makeMobSource()

        command.onMobBattleCommand(source, { actorId = playerActorId },
            { sourceAccuracy = 100, targetEvasion = 100, targetDefense = 0, targetVitality = 0 })

        assert(calls[1].amount == 8,
            'halved mob potency should deal 8, got ' .. tostring(calls[1].amount))
    end)

    it('A11: Lv30 mob autos on a Lv27 GLA stay in the joined band', function()
        -- A Lv27 GLA in the expected gear: the cut is relative to the expected defense.
        local expected = bahamut.stats.expectedForLevel(bahamut.classId.GLA, 27)
        local swing =
        {
            sourceAccuracy = 100,
            targetEvasion = 100,
            sourceLevel = 30,
            targetLevel = 27,
            sourceWeaponDelayMs = 4200,
            targetDefense = expected.gearDefense,
            targetVitality = expected.vitality,
        }
        local amounts = {}
        for _, dev in ipairs({ 0.0, 0.5, 0.999999 }) do
            local command = loadAutoAttackCommand({ 0.10, 0.5, dev, 0.5 })
            local source, calls = makeMobSource()
            command.onMobBattleCommand(source, { actorId = playerActorId }, swing)
            table.insert(amounts, calls[1].amount)
        end

        assert(amounts[1] >= 32 and amounts[3] <= 79,
            'Lv30 mob autos should land in [32, 79], got ' .. tostring(amounts[1]) .. '-' .. tostring(amounts[3]))
        assert(amounts[2] >= 56 and amounts[2] <= 63,
            'the median Lv30 mob auto should sit in [56, 63], got ' .. tostring(amounts[2]))
    end)

    it('a notorious monster never crits a lower-level player but a normal mob does', function()
        local function swingAt(notorious, playerLevel)
            local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5, 0.0 })
            local source, calls = makeMobSource()
            command.onMobBattleCommand(source, { actorId = playerActorId },
                {
                    sourceAccuracy = 100,
                    targetEvasion = 100,
                    sourceLevel = 58,
                    targetLevel = playerLevel,
                    sourceWeaponDelayMs = 4200,
                    sourceIsNotorious = notorious,
                    targetDefense = 0,
                    targetVitality = 0,
                })
            return calls[1]
        end

        local normal = swingAt(0, 50)
        local notorious = swingAt(1, 50)
        assert(normal.flag == 1, 'a normal mob should crit with a crit roll of 0')
        assert(notorious.flag ~= 1, 'a notorious monster should not crit a Lv50 player')
        assert(notorious.amount < normal.amount, 'the notorious swing should skip the crit multiplier')
        assert(swingAt(1, 58).flag == 1, 'a notorious monster should still crit an equal-level player')
    end)

    it('a pool combat_dmg_mult of 0.5 halves mob auto damage', function()
        local function swing(multiplier)
            local command = loadAutoAttackCommand({ 0.10, 0.5, 0.5, 0.5 })
            local source, calls = makeMobSource()
            command.onMobBattleCommand(source, { actorId = playerActorId },
                {
                    sourceAccuracy = 100,
                    targetEvasion = 100,
                    sourceLevel = 30,
                    targetLevel = 30,
                    sourceWeaponDelayMs = 4200,
                    sourceCombatDamageMultiplier = multiplier,
                    targetDefense = 0,
                    targetVitality = 0,
                })
            return calls[1].amount
        end

        assert(swing(1) == 71 and swing(0.5) == 36,
            'combat_dmg_mult 0.5 should halve 71 to 36, got ' .. tostring(swing(1)) .. ' and ' .. tostring(swing(0.5)))
    end)
end)


describe('placed Gigantoad six-command leaf', function()
    local function leaf()
        local env =
        {
            math = math,
            pairs = pairs,
            bahamut =
            {
                statusEffect = { EVASION_UP = 223039, SLOW = 223003, PARALYSIS = 223005, PACIFICATION = 223013 },
                actions = { run = function() end },
            },
        }
        local enum = assert(loadfile('scripts/enum/action.lua'))
        setfenv(enum, env)
        enum()
        local chunk = assert(loadfile('scripts/actions/mobskills/gigantoad.lua'))
        setfenv(chunk, env)
        return chunk()
    end

    local function invoke(id, landed, facing, avoided)
        local source, target = {}, { tp = 777, tpCalls = 0 }
        function target:setTP(value)
            self.tp = value
            self.tpCalls = self.tpCalls + 1
        end
        local calls = { damage = 0, noDamage = 0, statuses = {} }
        local action =
        {
            doAction = function() calls.damage = calls.damage + 1 end,
            doActionNoDamage = function() calls.noDamage = calls.noDamage + 1 end,
            hasLanded = function() return landed end,
            gazeAvoided = function() return avoided end,
            targetFacingGazeSource = facing,
            tryStatus = function(caster, recipient, params)
                calls.statuses[#calls.statuses + 1] = { recipient = recipient, params = params }
            end,
        }
        local params = { id = id, basePotency = 73, sourceLevel = 30, targetLevel = 30 }
        leaf().onMobWeaponSkill(source, target, params, action, {})
        return calls, source, target, action
    end

    it('keeps physical commands once and applies Livid Lap only on landed hits', function()
        for _, id in ipairs({ 23262, 23265, 23266 }) do
            local calls, _, _, action = invoke(id, true, true, false)
            assert(calls.damage == 1 and calls.noDamage == 0 and action.amount == 73)
            assert(#calls.statuses == (id == 23265 and 2 or 0))
        end

        local miss = invoke(23265, false, true, false)
        assert(#miss.statuses == 0)
        local hit = invoke(23265, true, true, false)
        assert(hit.statuses[1].params.statusId == 223003 and hit.statuses[1].params.statusDuration == 30)
        assert(hit.statuses[1].params.statusChance == 0.65)
        assert(hit.statuses[2].params.statusId == 223005 and hit.statuses[2].params.statusDuration == 20)
        assert(hit.statuses[2].params.statusChance == 0.55)
    end)

    it('removes exact TP once only through a facing unresisted non-damage gaze', function()
        local calls, _, target = invoke(23263, true, true, false)
        assert(calls.noDamage == 1 and calls.damage == 0 and target.tp == 0 and target.tpCalls == 1)
        local _, _, back = invoke(23263, true, false, false)
        local _, _, escaped = invoke(23263, true, true, true)
        assert(back.tp == 777 and back.tpCalls == 0 and escaped.tp == 777 and escaped.tpCalls == 0)
    end)

    it('owns self EvasionUp and gaze Pacification without physical damage', function()
        local self, source = invoke(23264, true, false, true)
        assert(self.noDamage == 1 and self.damage == 0 and #self.statuses == 1)
        assert(self.statuses[1].recipient == source and self.statuses[1].params.statusMagnitude == 25)
        assert(self.statuses[1].params.statusDuration == 30 and self.statuses[1].params.statusChance == 1)
        local gaze = invoke(23269, true, true, false)
        assert(gaze.noDamage == 1 and gaze.damage == 0 and #gaze.statuses == 1)
        assert(gaze.statuses[1].params.statusId == 223013 and gaze.statuses[1].params.statusChance == 0.75)
        assert(#invoke(23269, true, false, false).statuses == 0)
        assert(#invoke(23269, true, true, true).statuses == 0)
    end)
end)
