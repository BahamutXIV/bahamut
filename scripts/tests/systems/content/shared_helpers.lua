-----------------------------------
-- Spec: Shared Lua Helpers
-- The helpers duties, GM commands, lifts, actions and quests share, run
-- against plain fakes: companion assist and follow, the owner leash, nudge
-- arguments, the lift floor menu, the action tails, facing,
-- post bounds and the companion pack position.
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/utils/utils.lua')
dofile('scripts/utils/geometry.lua')
dofile('scripts/globals/gm_commands.lua')
dofile('scripts/globals/companion.lua')

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

local function loadInto(env, path)
    local chunk, err = assert(loadfile(path))
    setfenv(chunk, env)
    return chunk()
end

local function close(actual, expected, label)
    assert(math.abs(actual - expected) < 1e-9,
        label .. ' should be ' .. expected .. ', got ' .. tostring(actual))
end

describe('ally assist and follow', function()
    local ids = { ownerId = 1, companionId = 2, maxHp = 480 }

    local function newWorld()
        local env = setmetatable(
            { bahamut = { actorState = { ACTIVE = 'active' }, utils = bahamut.utils, mobModifier = bahamut.mobModifier } }, { __index = _G })
        loadInto(env, 'scripts/globals/ally.lua')
        local w = { log = {}, engaged = {}, state = {}, ally = env.bahamut.ally }
        w.ally.engageTarget = function(_companion, mob)
            w.engaged[#w.engaged + 1] = mob.actorId
            w.log[#w.log + 1] = 'engage ' .. mob.actorId
        end

        return w
    end

    local function newMob(actorId, x, z)
        local mob = { actorId = actorId, positionX = x, positionY = 1, positionZ = z, unhated = {} }
        function mob:removeEnmity(fromActorId)
            self.unhated[#self.unhated + 1] = fromActorId
        end

        return mob
    end

    local function newOwner(x, z, target)
        return
        {
            actorId = ids.ownerId,
            positionX = x,
            positionY = 5,
            positionZ = z,
            target = target,
        }
    end

    local function newCompanion(w, x, z, engaged)
        local companion =
        {
            actorId = ids.companionId,
            positionX = x,
            positionY = 1,
            positionZ = z,
            engaged = engaged == true,
            moves = {},
        }
        function companion:isEngaged() return self.engaged end

        function companion:clearEnmity() w.log[#w.log + 1] = 'clear' end

        function companion:setHP(hp) w.log[#w.log + 1] = 'heal ' .. hp end

        function companion:getMaxHP() return ids.maxHp end

        function companion:moveTo(x2, y2, z2, heading, state)
            self.moves[#self.moves + 1] = { x2, y2, z2, heading, state }
        end

        return companion
    end

    local function options(extra)
        local result =
        {
            leash = 20,
            range = 10,
            eligible = function(_state, mob) return mob.actorId ~= 102 and mob.actorId ~= 104 end,
        }
        for key, value in pairs(extra or {}) do
            result[key] = value
        end

        return result
    end

    it('engages the candidate nearest the companion, not the owner', function()
        local w = newWorld()
        local far, near = newMob(100, -5, 0), newMob(101, 6, 0)
        local owner, companion = newOwner(0, 0), newCompanion(w, 10, 0)
        local seen = {}
        local opts = options(
            {
                eligible = function(state, mob, who)
                    seen[#seen + 1] = { state == w.state, mob.actorId, who == owner }
                    return true
                end,
            })
        w.ally.assist(w.state, companion, owner, { far, near }, opts)
        assert(#w.engaged == 1 and w.engaged[1] == 101, 'the mob 4 from the companion beats the mob 5 from the owner')
        assert(w.state.companionTarget == 101, 'the pick is held in state')
        assert(#seen == 2 and seen[1][1] and seen[1][3] and seen[2][2] == 101,
            'eligible reads the state, each mob and the owner')
    end)

    it('skips a dead position, an ineligible mob and a mob out of the owner range', function()
        local w = newWorld()
        local unplaced = newMob(100, 0, 0)
        unplaced.positionY = 0
        local ineligible, outOfRange, valid = newMob(102, 3, 0), newMob(103, 12, 0), newMob(105, 9, 0)
        w.ally.assist(w.state, newCompanion(w, 0, 0), newOwner(0, 0),
            { unplaced, ineligible, outOfRange, valid }, options())
        assert(#w.engaged == 1 and w.engaged[1] == 105, 'only the placed, eligible mob within 10 of the owner qualifies')
    end)

    it('engages nothing while the companion trails the owner beyond the leash', function()
        local w = newWorld()
        w.ally.assist(w.state, newCompanion(w, 25, 0), newOwner(0, 0), { newMob(101, 6, 0) }, options())
        assert(#w.engaged == 0 and w.state.companionTarget == nil, 'a companion 25 from the owner holds fire')
    end)

    it('takes the owner target first only under ownerTargetFirst and only when it qualifies', function()
        local far, near = newMob(100, -5, 0), newMob(101, 6, 0)
        local w = newWorld()
        w.ally.assist(w.state, newCompanion(w, 10, 0), newOwner(0, 0, 100), { far, near },
            options({ ownerTargetFirst = true }))
        assert(w.engaged[1] == 100 and #w.engaged == 1, 'the owner target wins over the nearer mob')

        w = newWorld()
        w.ally.assist(w.state, newCompanion(w, 10, 0), newOwner(0, 0, 100), { far, near }, options())
        assert(w.engaged[1] == 101 and #w.engaged == 1, 'without the option the nearest mob wins')

        w = newWorld()
        w.ally.assist(w.state, newCompanion(w, 10, 0), newOwner(0, 0, 102), { far, near, newMob(102, 1, 0) },
            options({ ownerTargetFirst = true }))
        assert(w.engaged[1] == 101 and #w.engaged == 1, 'an ineligible owner target falls back to the nearest mob')
    end)

    it('sets the assist modifier from a flag', function()
        local w = newWorld()
        local writes = {}
        local ally = { setMobMod = function(_self, id, value) writes[#writes + 1] = id .. '=' .. value end }
        w.ally.setAssist(ally, true)
        w.ally.setAssist(ally, false)
        assert(table.concat(writes, ',') == bahamut.mobModifier.ALLY_ASSIST .. '=1,'
            .. bahamut.mobModifier.ALLY_ASSIST .. '=0', 'the flag maps to one and zero')
    end)

    it('keeps a held target that still qualifies without a new engage', function()
        local w = newWorld()
        w.state.companionTarget = 101
        local companion = newCompanion(w, 10, 0, true)
        w.ally.assist(w.state, companion, newOwner(0, 0), { newMob(100, 9, 0), newMob(101, 6, 0) }, options())
        assert(#w.log == 0 and w.state.companionTarget == 101, 'no clear, heal or engage')
    end)

    it('clears enmity and heals when the held target stops qualifying, then picks again', function()
        local w = newWorld()
        w.state.companionTarget = 101
        local lost, successor = newMob(101, 6, 0), newMob(100, 9, 0)
        local companion = newCompanion(w, 10, 0, true)
        w.ally.assist(w.state, companion, newOwner(0, 0), { successor, lost },
            options({ eligible = function(_state, mob) return mob.actorId == 100 end }))
        assert(#lost.unhated == 1 and lost.unhated[1] == ids.companionId and #successor.unhated == 0,
            'only the lost target drops the companion from its enmity')
        assert(table.concat(w.log, ',') == 'clear,heal 480,engage 100', 'clear and heal come before the next engage')
        assert(w.state.companionTarget == 100, 'the next pick is held')
    end)

    it('drops enmity on every live mob when the companion fights with no held target', function()
        local w = newWorld()
        local a, b = newMob(100, 9, 0), newMob(101, 6, 0)
        local unplaced = newMob(106, 0, 0)
        unplaced.positionY = 0
        local companion = newCompanion(w, 10, 0, true)
        w.ally.assist(w.state, companion, newOwner(0, 0), { a, b, unplaced },
            options({ eligible = function() return false end }))
        assert(#a.unhated == 1 and #b.unhated == 1 and #unplaced.unhated == 0, 'each live mob drops the companion')
        assert(table.concat(w.log, ',') == 'clear,heal 480', 'no pick follows')
        assert(w.state.companionTarget == nil)
    end)

    it('does not move a companion inside or exactly at the lead distance', function()
        local w = newWorld()
        local companion = newCompanion(w, 0, 0)
        w.ally.follow(companion, newOwner(3, 0), 4, 3)
        w.ally.follow(companion, newOwner(4, 0), 4, 3)
        assert(#companion.moves == 0)
    end)

    it('steps toward the owner at the owner height, facing the step', function()
        local w = newWorld()
        local companion = newCompanion(w, 0, 0)
        w.ally.follow(companion, newOwner(10, 0), 4, 3)
        local move = companion.moves[1]
        assert(#companion.moves == 1)
        close(move[1], 3, 'x')
        assert(move[2] == 5 and move[3] == 0, 'height is the owner height, z is unchanged')
        close(move[4], math.pi / 2, 'heading')
        assert(move[5] == 'active')
    end)

    it('never steps past the owner', function()
        local w = newWorld()
        local companion = newCompanion(w, 0, 0)
        w.ally.follow(companion, newOwner(0, 6), 1, 10)
        assert(companion.moves[1][1] == 0 and companion.moves[1][3] == 6, 'a long step lands on the owner')
    end)
end)

describe('Content sendLine and checkLeash', function()
    local masterActorId = 7

    local function newWorld()
        local w = { messages = {} }
        local env = {}
        for _, name in ipairs({ 'pairs', 'type', 'math', 'error', 'setmetatable', 'rawget', 'rawset' }) do
            env[name] = _G[name]
        end

        env.bahamut = { messageType = bahamut.messageType, gameMessage = bahamut.gameMessage }
        env.getWorldMaster = function() return { actorId = masterActorId } end
        local Content = bahamut.test.content.load(env)
        w.content = Content:new({})
        w.area =
        {
            sendGameMessage = function(_, actorId, messageId, messageType, ...)
                w.messages[#w.messages + 1] =
                    { actorId = actorId, id = messageId, messageType = messageType, args = { ... } }
            end,
        }
        return w
    end

    it('resets the away count with no line while the owner is within the limit', function()
        local w = newWorld()
        local run = { awayTicks = 3 }
        local away, expired = w.content:checkLeash(run, w.area, 20, 20, 3)
        assert(away == false and expired == false and run.awayTicks == 0 and #w.messages == 0)
    end)

    it('warns once on the first tick away and expires on the tick count', function()
        local w = newWorld()
        local run = { awayTicks = 0 }
        local away, expired = w.content:checkLeash(run, w.area, 25, 20, 3)
        assert(away == true and expired == false and run.awayTicks == 1, 'first tick away')
        assert(#w.messages == 1 and w.messages[1].id == bahamut.gameMessage.LEAVING_INSTANCE
            and w.messages[1].actorId == masterActorId and w.messages[1].messageType == bahamut.messageType.SYSTEM,
            'the first tick warns')
        away, expired = w.content:checkLeash(run, w.area, 25, 20, 3)
        assert(away == true and expired == false and run.awayTicks == 2 and #w.messages == 1, 'second tick is silent')
        away, expired = w.content:checkLeash(run, w.area, 25, 20, 3)
        assert(away == true and expired == true and run.awayTicks == 3 and #w.messages == 1, 'third tick expires')
    end)

end)

describe('bahamut.gmCommands.parseMovement', function()
    local directions = { UP = 1, DOWN = -1 }
    local usage = 'up or down'

    local function parse(arg1, arg2)
        return bahamut.gmCommands.parseMovement(arg1, arg2, directions, usage)
    end

    it('defaults to a distance of 5 and direction 0', function()
        local distance, direction = parse(nil, nil)
        assert(distance == 5 and direction == 0)
    end)

    it('reads a distance and a direction word in either order, in any case', function()
        local distance, direction = parse('10', 'UP')
        assert(distance == 10 and direction == 1, 'distance first')
        distance, direction = parse('up', '10')
        assert(distance == 10 and direction == 1, 'word first')
        distance, direction = parse('3', 'down')
        assert(distance == 3 and direction == -1, 'lower case')
    end)

    it('refuses an unknown direction word with the pair it was given', function()
        local distance, text = parse('10', 'sideways')
        assert(distance == nil)
        assert(text == 'Unrecognized parameters "10 sideways". Use a distance and an optional up or down.', text)
        distance, text = parse('sideways', nil)
        assert(distance == nil)
        assert(text == 'Unrecognized parameters "sideways". Use a distance and an optional up or down.', text)
    end)

    it('refuses two words and a lone direction with no distance', function()
        local distance, text = parse('up', 'down')
        assert(distance == nil and text == 'Unrecognized parameters "up down". Use a distance and an optional up or down.', text)
    end)

    it('refuses a non-finite distance in either place', function()
        local distance, text = parse('1e999', nil)
        assert(distance == nil and text == 'Distance must be a finite number.', text)
        distance, text = parse('up', '1e999')
        assert(distance == nil and text == 'Distance must be a finite number.', text)
        distance, text = parse('-1e999', 'up')
        assert(distance == nil and text == 'Distance must be a finite number.', text)
    end)
end)

describe('bahamut.lifts.askFloor', function()
    local destinations =
    {
        [1] = { 10.5, 20.5, 30.5, 1.5, 100 },
        [2] = { 11, 21, 31, 2, 101 },
    }

    local function ride(answer)
        local log = {}
        local env = setmetatable({ bahamut = {} }, { __index = _G })
        env.callClientFunction = function(_player, eventName, choice)
            log[#log + 1] = 'ask ' .. eventName .. ' ' .. choice
            if choice == 0 then
                return answer
            end
        end
        env.getWorldManager = function()
            return
            {
                changeZone = function(_, _player, area, scene, delay, x, y, z, rotation, zoneId)
                    log[#log + 1] = table.concat({ 'warp', tostring(area), scene, delay, x, y, z, rotation, zoneId }, ' ')
                end,
            }
        end
        loadInto(env, 'scripts/globals/lifts.lua')
        env.bahamut.lifts.askFloor({}, 'elevatorEvent', destinations)
        return log
    end

    it('asks, confirms the choice, then warps to its landing', function()
        local log = ride(2)
        assert(table.concat(log, ';') == 'ask elevatorEvent 0;ask elevatorEvent 2;warp nil 0 15 11 21 31 2 101', table.concat(log, ';'))
    end)

    it('leaves the player where they are for any other answer', function()
        for _, answer in ipairs({ 0, 3, -1 }) do
            local log = ride(answer)
            assert(#log == 1 and log[1] == 'ask elevatorEvent 0', 'answer ' .. answer .. ' only asks')
        end
    end)
end)

describe('bahamut.actions callback tails', function()
    local actions

    setup(function()
        local env = setmetatable({ bahamut = {} }, { __index = _G })
        -- The sandbox requires its own copy of a shared file, never the host's.
        env.require = function(name)
            return loadInto(env, 'scripts/' .. name .. '.lua')
        end
        dofile('scripts/tests/helpers/action_owners.lua').load(function(path)
            return loadInto(env, path)
        end)
        actions = env.bahamut.actions
    end)

    local function run(tail, params)
        local caster, target, container = { name = 'caster' }, { name = 'target' }, {}
        local log = {}
        local action = {}
        action.doAction = function(source, recipient, values, results)
            assert(source == caster and values == params and results == container)
            log[#log + 1] = 'doAction ' .. tostring(action.amount) .. ' ' .. recipient.name
        end
        action.doActionNoDamage = function(source, recipient, values, results)
            assert(source == caster and values == params and results == container)
            log[#log + 1] = 'doActionNoDamage ' .. tostring(action.amount) .. ' ' .. recipient.name
        end
        action.tryStatus = function(source, recipient, values, results, enabled)
            assert(source == caster and values == params and results == container)
            log[#log + 1] = 'tryStatus ' .. recipient.name .. ' ' .. tostring(enabled)
        end
        tail(caster, target, params, action, container)
        return table.concat(log, ';')
    end

    it('potencyHit sets the amount from the base potency, then acts, with no status', function()
        assert(run(actions.potencyHit, { basePotency = 150 }) == 'doAction 150 target')
    end)

    it('potencyHitAndStatus acts at the base potency, then rolls the status on the target', function()
        assert(run(actions.potencyHitAndStatus, { basePotency = 150 }) == 'doAction 150 target;tryStatus target true')
    end)

    it('selfStatus acts on the target without an amount, then rolls the status on the caster', function()
        assert(run(actions.selfStatus, { basePotency = 150 }) == 'doAction nil target;tryStatus caster true')
    end)

    it('noDamageStatus acts without damage, then rolls the status on the target', function()
        assert(run(actions.noDamageStatus, { basePotency = 150 }) == 'doActionNoDamage nil target;tryStatus target true')
    end)
end)

describe('bahamut.utils.faceRotation', function()
    it('faces the four axes and the diagonals', function()
        close(bahamut.utils.faceRotation(0, 0, 0, 1), 0, 'toward +Z')
        close(bahamut.utils.faceRotation(0, 0, 1, 0), math.pi / 2, 'toward +X')
        close(bahamut.utils.faceRotation(0, 0, -1, 0), -math.pi / 2, 'toward -X wraps down')
        close(bahamut.utils.faceRotation(0, 0, 1, 1), math.pi / 4, 'toward +X +Z wraps down')
        close(bahamut.utils.faceRotation(0, 0, -1, 1), -math.pi / 4, 'toward -X +Z wraps down')
        close(bahamut.utils.faceRotation(0, 0, -1, -1), -3 * math.pi / 4, 'toward -X -Z wraps down')
        close(bahamut.utils.faceRotation(0, 0, 0, -1), math.pi, 'toward -Z stays at pi')
    end)

end)

describe('bahamut.utils.withinPost', function()
    local post = { x = 100, y = 50, z = 200 }

    -- An actor position is 0-indexed: x, y, z.
    local function at(x, y, z)
        return { [0] = x, [1] = y, [2] = z }
    end

    it('includes the radius edge and excludes just past it', function()
        assert(bahamut.utils.withinPost(at(110, 50, 200), post, 10, 6) == true, 'x edge')
        assert(bahamut.utils.withinPost(at(100, 50, 190), post, 10, 6) == true, 'z edge')
        assert(bahamut.utils.withinPost(at(110.001, 50, 200), post, 10, 6) == false, 'just past in x')
        assert(bahamut.utils.withinPost(at(100, 50, 210.001), post, 10, 6) == false, 'just past in z')
        assert(bahamut.utils.withinPost(at(106, 50, 208), post, 10, 6) == true, '6-8-10 sits on the edge')
        assert(bahamut.utils.withinPost(at(108, 50, 207), post, 10, 6) == false, '8-7 is past 10')
    end)

    it('allows the height tolerance either side of post.y and not beyond it', function()
        assert(bahamut.utils.withinPost(at(100, 56, 200), post, 10, 6) == true, 'six above')
        assert(bahamut.utils.withinPost(at(100, 44, 200), post, 10, 6) == true, 'six below')
        assert(bahamut.utils.withinPost(at(100, 56.5, 200), post, 10, 6) == false, 'past six above')
        assert(bahamut.utils.withinPost(at(100, 43, 200), post, 10, 6) == false, 'past six below')
    end)
end)

describe('bahamut.companion.packPosition', function()
    it('keeps personalities 1 to 6 and 9 and swaps 7 and 8', function()
        for _, row in ipairs(
            { { 1, 1 }, { 2, 2 }, { 3, 3 }, { 4, 4 }, { 5, 5 }, { 6, 6 }, { 7, 8 }, { 8, 7 }, { 9, 9 } }) do
            assert(bahamut.companion.packPosition(row[1]) == row[2],
                'personality ' .. row[1] .. ' should read ' .. row[2])
        end
    end)

    it('reads no personality as 1 and clamps into 1 to 9', function()
        assert(bahamut.companion.packPosition(nil) == 1)
        assert(bahamut.companion.packPosition(0) == 1)
        assert(bahamut.companion.packPosition(-3) == 1)
        assert(bahamut.companion.packPosition(12) == 9)
    end)
end)
