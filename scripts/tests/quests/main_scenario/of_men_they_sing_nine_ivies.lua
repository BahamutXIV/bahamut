-----------------------------------
-- Spec: Of Men They Sing Nine Ivies
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')

describe('SimpleContentMan40201 search onUpdate contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    dofile('scripts/enum/actor_state.lua')
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/enum/enpc_class.lua')
    dofile('scripts/enum/game_message.lua')
    dofile('scripts/enum/quest_text.lua')
    dofile('scripts/enum/actor_id.lua')
    dofile('scripts/data/instance_routes.lua')
    dofile('scripts/data/duty_trails.lua')
    dofile('scripts/utils/utils.lua')
    dofile('scripts/globals/trail.lua')

    local contentPath = 'scripts/instances/quests/East_Shroud/Of_Men_They_Sing.lua'

    local ZONE = bahamut.zone.EAST_SHROUD
    -- MakeContentBattleNpcActorId packs the spawn slot in the low byte.
    local function contentNpcActorId(spawnSlot)
        return 1073741824 + (ZONE * 524288) + 0x40000 + (spawnSlot % 1000)
    end

    local PLAYER_ID = 40001 -- the area:getPlayers() roster entry and the hook player share the actor id
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000
    local MINIMUM_HP_LOCK = 114
    local HOUND_HP = 1163
    local COMPANION_MAX_HP = 2400

    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_ENTERED = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE
    local TEXT_LEAVING = bahamut.gameMessage.LEAVING_INSTANCE
    local TEXT_LEFT = bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE
    -- worldMaster rows the message enum does not pin.
    local TEXT_SECONDS = 25019
    local JOURNAL_PROJECTION = 25116
    local SAY = bahamut.messageType.SAY
    local SYSTEM = bahamut.messageType.SYSTEM
    local PACK_ARRIVAL = bahamut.questText.ofMenTheySing.MUST_GUARD_HER_OUR_LIVES
    local PACK_FIRST_KILL = bahamut.questText.ofMenTheySing.LOOK_WHAT_WRAPPED_ABOUT_HOUNDS
    local PACK_SECOND_KILL = bahamut.questText.ofMenTheySing.THATS_RINGS_FASTENED_HOUNDS_THOSE
    local WIN_SIGNAL = bahamut.instance.outcomes.SimpleContentMan40201.winSignal

    local DUTY_LIMIT_S = 30 * 60
    local WALK_START_TICK = 4
    local LEAD_STEP = 6.0
    local CATCH_UP_STEP = 9.0
    local ENGAGE_DELAY_S = 10
    local SETTLE_DELAY_S = 6
    local SIGNAL_RESEND_S = 5
    local LEASH_TICKS = 10
    local RUN_STEP = 6.8

    local COMPANION_CLASS_ID = 1070005
    local COMPANION_NICKNAME = 'Corwin'
    local SCOUT_CLASS_ID = 1001239

    local spawn = bahamut.battleNpcSpawn.EAST_SHROUD
    local COMPANION_BNPC_ID = spawn.PATH_COMPANION_2
    local RING_BNPC_ID = spawn.CONTENT_PRIVATE_AREA_RANGE_2
    local HOUND_BNPC_IDS = { spawn.BLOODHOUND_1, spawn.BLOODHOUND_2 }

    local LANDING = { x = 1970.677, y = 34.220, z = -1465.982, rot = 3.033 }
    -- The spawn row the companion and the ring stand on, three yalms along the trail.
    local COMPANION_SPAWN = { x = 1971.073, y = 34.143, z = -1468.956 }
    local SCOUT_POST = { x = 1852.386, y = 16.784, z = -1707.334, rot = -0.302 }
    local HOUND_POSTS =
    {
        [spawn.BLOODHOUND_1] = { x = 1849.898, y = 18.714, z = -1714.503 },
        [spawn.BLOODHOUND_2] = { x = 1854.605, y = 17.494, z = -1708.501 },
    }

    local function approx(a, b, eps)
        return type(a) == 'number' and type(b) == 'number' and math.abs(a - b) <= (eps or 0.001)
    end

    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isMsgFrom(owner, id)
        return function(o) return o.tag == 'msg' and o.owner == owner and o.id == id end
    end
    local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
    local function isMoveOf(actorId) return function(o) return o.tag == 'moveto' and o.actorId == actorId end end
    local function isEngageOf(actorId, target)
        return function(o) return o.tag == 'engage' and o.actor == actorId and o.target == target end
    end
    local function isSetFlag(name, value)
        return function(o) return o.tag == 'setflag' and o.name == name and o.value == value end
    end
    local function isTimeLeft(id, value)
        return function(o) return o.tag == 'msg' and o.id == id and o.params[1] == value end
    end

    local function opCount(rec, pred, from, to)
        local n = 0
        for index = (from or 0) + 1, to or #rec.ops do
            if pred(rec.ops[index]) then n = n + 1 end
        end

        return n
    end

    local function opIndex(rec, pred, from)
        for index = (from or 0) + 1, #rec.ops do
            if pred(rec.ops[index]) then return index end
        end

        return nil
    end

    local function opsMatching(rec, pred, from)
        local found = {}
        for index = (from or 0) + 1, #rec.ops do
            if pred(rec.ops[index]) then found[#found + 1] = rec.ops[index] end
        end

        return found
    end

    -- moveTo records the command and the engine applies it after the tick, so the
    -- handle keeps the last applied position for the rest of the tick.
    local function makeHandle(id, rec, moving)
        local a = { actorId = id, positionX = 0, positionY = 0, positionZ = 0 }
        a.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        a.changeState = function(self, state)
            rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
        end
        a.moveTo = function(self, x, y, z, rot, state)
            rec.ops[#rec.ops + 1] =
            { tag = 'moveto', actorId = self.actorId, x = x, y = y, z = z, rot = rot, state = state }
            self._pending = { x = x, y = y, z = z }
        end
        moving[#moving + 1] = a
        return a
    end

    -- _enmity is the engine's enmity table and _engaged the combatEngaged mirror
    -- isEngaged reads; the world copies one onto the other after each tick.
    local function promote(a, rec, post, maxHp)
        a.positionX, a.positionY, a.positionZ = post.x, post.y, post.z
        a._enmity = false
        a._engaged = false
        a._maxHp = maxHp
        a._hp = maxHp
        a.isEngaged = function(self) return self._engaged == true end
        a.clearEnmity = function(self)
            self._enmity = false
            rec.ops[#rec.ops + 1] = { tag = 'clearenmity', actorId = self.actorId }
        end
        a.removeEnmity = function(self, target)
            rec.ops[#rec.ops + 1] = { tag = 'removeenmity', actorId = self.actorId, target = target }
        end
        a.getHP = function(self) return self._hp end
        a.getMaxHP = function(self) return self._maxHp end
        a.setHP = function(self, hp)
            self._hp = hp
            rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, val = hp }
        end
        return a
    end

    -- The default world is a landed run at Prog 10: the companion and the ring on
    -- their spawn row, the hounds on their homes, the player on the landing.
    local function makeWorld(opts)
        opts = opts or {}
        local rec =
        {
            ops = {},
            spawnIds = {},
            spawns = {},
            spawnHandles = {},
            directorAdds = {},
            spawnedActors = {},
            charVars = opts.charVars or {},
            prog = opts.prog or 10,
        }

        local env = {}
        env._G = env
        for _, name in ipairs(
            {
                'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
                'select', 'string', 'table', 'math', 'print',
                'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
                'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
            }) do
            env[name] = _G[name]
        end

        local instanceActors = {}
        local area = { runId = 1, _players = {}, _mobs = {}, _allies = {} }
        local promoted = {}
        local moving = {}

        local worldManager = {}
        worldManager.spawnBattleNpcById = function(bnpcId, spawnArea, classId, displayName)
            assert(type(bnpcId) == 'number',
                'spawnBattleNpcById needs a pinned battle npc id; is battle_npc_spawn.lua regenerated?')
            rec.spawnIds[#rec.spawnIds + 1] = bnpcId
            rec.spawns[#rec.spawns + 1] =
            { bnpcId = bnpcId, area = spawnArea, classId = classId, displayName = displayName }
            rec.ops[#rec.ops + 1] = { tag = 'spawnBnpc', bnpcId = bnpcId }
            if opts.noCompanion and bnpcId == COMPANION_BNPC_ID then
                return nil
            end

            local handle = makeHandle(contentNpcActorId(bnpcId), rec, moving)
            rec.spawnHandles[bnpcId] = handle
            if HOUND_POSTS[bnpcId] ~= nil then
                promote(handle, rec, HOUND_POSTS[bnpcId], HOUND_HP)
                promoted[#promoted + 1] = handle
                area._mobs[#area._mobs + 1] = handle
            end

            return handle
        end
        worldManager.warpToPublicArea = function(_self, actor, x, y, z, rot)
            rec.ops[#rec.ops + 1] =
            { tag = 'warpPublic', actorId = actor and actor.actorId, x = x, y = y, z = z, rot = rot }
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        -- The roster entry has no quest surface, so every quest read names the hook's full player
        -- handle. As the engine's player descriptor, it carries its point only through getPos,
        -- indexed from 0, and has no positionX or rotation field.
        local hookPos = { x = 0, y = 0, z = 0, rot = 0 }
        local hookPlayer = { actorId = HOOK_ID }
        if not opts.hookOffline then
            hookPos.x, hookPos.y, hookPos.z, hookPos.rot = LANDING.x, LANDING.y, LANDING.z, LANDING.rot
        end

        hookPlayer.getPos = function()
            return { [0] = hookPos.x, [1] = hookPos.y, [2] = hookPos.z, [3] = hookPos.rot }
        end

        local function assertHookSubject(subject, method)
            assert(rawequal(subject, hookPlayer),
                'Quest:' .. method .. ' must take the hook player, not the area:getPlayers() roster entry')
        end
        env.Quest =
        {
            getByQuestId = function(_id)
                return
                {
                    getProg = function(_self, subject)
                        assertHookSubject(subject, 'getProg')
                        return rec.prog
                    end,
                    getFlag = function(_self, subject, name)
                        assertHookSubject(subject, 'getFlag')
                        return rec.charVars[name] == true
                    end,
                    setFlag = function(_self, subject, name, value)
                        assertHookSubject(subject, 'setFlag')
                        rec.charVars[name] = value
                        rec.ops[#rec.ops + 1] = { tag = 'setflag', name = name, value = value }
                    end,
                    setCharVar = function(_self, subject, name, value)
                        assertHookSubject(subject, 'setCharVar')
                        rec.charVars[name] = value
                        rec.ops[#rec.ops + 1] = { tag = 'setcharvar', name = name, value = value }
                    end,
                }
            end,
        }
        env.bahamut =
        {
            messageType = bahamut.messageType,
            gameMessage = bahamut.gameMessage,
            questText = bahamut.questText,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            actorId = bahamut.actorId,
            quest = bahamut.quest,
            enpcClass = bahamut.enpcClass,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            instance = bahamut.instance,
            dutyTrails = bahamut.dutyTrails,
            trail = bahamut.trail,
            modifier = { MINIMUM_HP_LOCK = MINIMUM_HP_LOCK },
            ally =
            {
                engageTarget = function(actor, target)
                    rec.ops[#rec.ops + 1] =
                    { tag = 'engage', actor = actor and actor.actorId, target = target and target.actorId }
                    if actor then
                        actor._enmity = true
                        actor._engaged = true
                    end
                end,
            },
        }
        env.bahamut.utils = bahamut.utils
        env.math = math
        -- assist and follow are the real helpers; engage stays the recording fake.
        local engageTarget = env.bahamut.ally.engageTarget
        for _, helperPath in ipairs(
            {
                'scripts/globals/ally.lua',
                'scripts/globals/companion.lua',
            }) do
            local helper, helperErr = loadfile(helperPath)
            assert(helper, 'failed to loadfile ' .. helperPath .. ': ' .. tostring(helperErr))
            setfenv(helper, env)
            helper()
        end

        env.bahamut.ally.engageTarget = engageTarget

        local director =
        {
            addMember = function(_self, member) rec.directorAdds[#rec.directorAdds + 1] = member end,
            startContentGroup = function(_self) rec.ops[#rec.ops + 1] = { tag = 'startContentGroup' } end,
        }

        area.getPlayers = function(self)
            local i = 0
            return function()
                i = i + 1
                return self._players[i]
            end
        end
        area.getMobs = function(self) return self._mobs end
        area.getAllies = function(self) return self._allies end
        area.sendGameMessage = function(_self, owner, id, logType, ...)
            rec.ops[#rec.ops + 1] =
            { tag = 'msg', owner = owner, id = id, logType = logType, params = { n = select('#', ...), ... } }
        end
        area.setQuestPhase = function(_self, questActorId, phase)
            rec.ops[#rec.ops + 1] = { tag = 'setphase', questActorId = questActorId, phase = phase }
        end
        area.contentFinished = function(_self)
            rec.ops[#rec.ops + 1] = { tag = 'contentFinished' }
        end
        area.spawnActor = function(_self, classId, uniqueId, x, y, z, rot, motionPack)
            local handle = makeHandle(60000 + #rec.spawnedActors, rec, moving)
            handle.positionX, handle.positionY, handle.positionZ = x, y, z
            rec.spawnedActors[#rec.spawnedActors + 1] =
            {
                actorId = handle.actorId,
                classId = classId,
                uniqueId = uniqueId,
                x = x,
                y = y,
                z = z,
                rot = rot,
                motionPack = motionPack,
            }
            rec.ops[#rec.ops + 1] = { tag = 'spawnActor', classId = classId, uniqueId = uniqueId }
            rec.scout = handle
            instanceActors[handle.actorId] = handle
            return handle
        end
        area.getContentDirector = function() return director end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table' and type(content.onUpdate) == 'function',
            'the content chunk returns a table with onUpdate')

        local w = { content = content, rec = rec, area = area, dead = false, elapsed = 0 }
        w.T = bahamut.trail.new(bahamut.dutyTrails.ofMenTheySing)
        hookPlayer.currentParty =
        {
            addMember = function(_self, memberActorId)
                rec.ops[#rec.ops + 1] = { tag = 'party', actorId = memberActorId }
            end,
        }
        hookPlayer.setMod = function(self, mod, val)
            rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
        end
        hookPlayer.getSNpcActorClassId = function() return COMPANION_CLASS_ID end
        hookPlayer.getSNpcNickname = function() return COMPANION_NICKNAME end
        hookPlayer.getSNpcPersonality = function() return opts.personality or 1 end
        hookPlayer.getActorInInstance = function(_self, actorId) return instanceActors[actorId] end
        hookPlayer.isDead = function() return w.dead end

        content.onCreate(hookPlayer, area, director)

        local player = { actorId = PLAYER_ID, positionX = LANDING.x, positionY = LANDING.y, positionZ = LANDING.z }
        area._players = { player }

        local companion = rec.spawnHandles[COMPANION_BNPC_ID]
        local companionAt = opts.companionAt or COMPANION_SPAWN
        if companion ~= nil then
            promote(companion, rec, companionAt, COMPANION_MAX_HP)
            instanceActors[companion.actorId] = companion
            area._allies[#area._allies + 1] = companion
            promoted[#promoted + 1] = companion
        end

        local ring = rec.spawnHandles[RING_BNPC_ID]
        if ring ~= nil then
            ring.positionX, ring.positionY, ring.positionZ = COMPANION_SPAWN.x, COMPANION_SPAWN.y, COMPANION_SPAWN.z
            area._allies[#area._allies + 1] = ring
        end

        w.hookPlayer, w.director, w.player = hookPlayer, director, player
        w.hookPos = hookPos
        w.companion, w.ring, w.scout = companion, ring, rec.scout
        w.hounds = { rec.spawnHandles[HOUND_BNPC_IDS[1]], rec.spawnHandles[HOUND_BNPC_IDS[2]] }
        w.setProg = function(prog) rec.prog = prog end
        -- The roster entry and the hook handle are the same player.
        w.place = function(x, z, y)
            player.positionX, player.positionY, player.positionZ = x, y or LANDING.y, z
            hookPos.x, hookPos.y, hookPos.z = x, y or LANDING.y, z
        end
        -- A lift keeps the owner's y apart from the trail's, so a copied y shows.
        w.placeAlong = function(distance, lift)
            local x, y, z = bahamut.trail.pointAt(w.T, distance)
            w.place(x, z, y + (lift or 0))
        end
        w.ownerAlong = function()
            return (bahamut.trail.project(w.T, player.positionX, player.positionZ))
        end
        w.tick = function()
            w.elapsed = w.elapsed + 1
            content.onUpdate(hookPlayer, area)
            for _, handle in ipairs(moving) do
                if handle._pending ~= nil then
                    handle.positionX, handle.positionY, handle.positionZ = handle._pending.x, handle._pending.y,
                        handle._pending.z
                    handle._pending = nil
                end
            end

            for _, handle in ipairs(promoted) do
                handle._engaged = handle._enmity
            end
        end
        w.ticks = function(count)
            for _ = 1, count do w.tick() end
        end
        w.tickTo = function(second)
            while w.elapsed < second do w.tick() end
        end
        -- An engagement the engine starts on its own, as when the player strikes a hound.
        w.engineEngage = function(actor)
            actor._enmity = true
            actor._engaged = true
        end
        -- A defeated roster member drops out of area:getMobs().
        w.kill = function(actor)
            for index, mob in ipairs(area._mobs) do
                if mob == actor then
                    table.remove(area._mobs, index)
                    break
                end
            end
        end
        w.abort = function() content.onAbort(hookPlayer, area, director) end
        w.mark = function() return #rec.ops end
        return w
    end

    local function pointAt(w, distance)
        return bahamut.trail.pointAt(w.T, distance)
    end

    local function horizontal(ax, az, bx, bz)
        return bahamut.utils.horizontalDistance(ax, az, bx, bz)
    end

    local function seatOf(w, at)
        return (bahamut.trail.project(w.T, at.x, at.z))
    end

    local function companionMoves(w, from)
        return opsMatching(w.rec, isMoveOf(w.companion.actorId), from)
    end

    local function assertMoveAt(w, move, distance, label)
        local x, y, z, rot = pointAt(w, distance)
        assert(move ~= nil, label .. ' moves the companion')
        assert(approx(move.x, x) and approx(move.y, y) and approx(move.z, z) and approx(move.rot, rot)
            and move.state == bahamut.actorState.ACTIVE,
            label .. ' sends her to the trail point at ' .. string.format('%.3f', distance) .. ' ('
            .. string.format('%.3f, %.3f, %.3f, %.3f', x, y, z, rot) .. '), got ('
            .. string.format('%.3f, %.3f, %.3f, %.3f', move.x, move.y, move.z, move.rot) .. ')')
    end

    local function isSayOf(w, id)
        return function(o)
            return o.tag == 'msg' and o.owner == w.companion.actorId and o.id == id and o.logType == SAY
        end
    end

    -- A point this far from the scout's post along the line to the man40220 mark,
    -- which keeps it beside the trail's last legs.
    local function nearScout(distance)
        local dx, dz = 1870.347 - SCOUT_POST.x, -1731.395 - SCOUT_POST.z
        local length = math.sqrt(dx * dx + dz * dz)
        return SCOUT_POST.x + dx / length * distance, SCOUT_POST.z + dz / length * distance
    end

    -- Walks the companion with the owner a fixed gap behind her cursor, one lead step a tick.
    local function walkBehind(w, cursor, ticks, gap)
        for _ = 1, ticks do
            w.placeAlong(math.max(cursor - gap, 0), 1.5)
            w.tick()
            cursor = cursor + LEAD_STEP
        end

        return cursor
    end

    -- Every failure keeps journal 5 (no setphase, no 25116, no Prog write). The
    -- eject variant prints 50012 then 34110 and warps the player out in place.
    local function assertFail(w, from, variant, label, expectedWarp)
        local rec = w.rec
        local iUnbound = opIndex(rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND), from)
        local iLeft = opIndex(rec, isMsgFrom(WORLD_MASTER_ID, TEXT_LEFT), from)
        local iFinished = opIndex(rec, isTag('contentFinished'), from)
        local iWarp = opIndex(rec, isTag('warpPublic'), from)
        assert(iUnbound and iFinished and iUnbound < iFinished, label .. ' unbinds, then closes the content')
        assert(rec.ops[iUnbound].logType == SYSTEM and rec.ops[iUnbound].params.n == 0,
            label .. ' unbinds with a plain system line')
        if variant == 'eject' then
            assert(iLeft and iWarp and iUnbound < iLeft and iLeft < iFinished and iFinished < iWarp,
                label .. ' keeps the order 50012, 34110, contentFinished, warp')
            local warp = rec.ops[iWarp]
            local expected = expectedWarp or
                {
                    x = w.hookPos.x,
                    y = w.hookPos.y,
                    z = w.hookPos.z,
                    rot = w.hookPos.rot,
                }
            assert(warp.actorId == HOOK_ID and approx(warp.x, expected.x) and approx(warp.y, expected.y)
                and approx(warp.z, expected.z) and approx(warp.rot, expected.rot),
                label .. ' ejects the starter in place at (' .. expected.x .. ', ' .. expected.y .. ', '
                .. expected.z .. ', ' .. expected.rot .. '), got (' .. tostring(warp.x) .. ', ' .. tostring(warp.y)
                .. ', ' .. tostring(warp.z) .. ', ' .. tostring(warp.rot) .. ')')
        else
            assert(iLeft == nil and iWarp == nil, label .. ' prints no 34110 and ejects no one')
        end

        assert(opCount(rec, isTag('setphase'), from) == 0, label .. ' writes no journal phase')
        assert(opCount(rec, isMsgId(JOURNAL_PROJECTION), from) == 0, label .. ' prints no journal line')
        assert(opCount(rec, function(o) return o.tag == 'setcharvar' and o.name == 'Prog' end) == 0,
            label .. ' never writes the Prog')
        assert(opCount(rec, isTag('contentFinished')) == 1, label .. ' closes the content once')
    end

    -- Guards the roster: two hostiles off their rows, the ring, the scout post,
    -- then the player's own companion held passive, with a kept CampSceneSeen.
    it('onCreate spawns the hounds, the ring, the scout and the companion', function()
        local w = makeWorld({ charVars = { CampSceneSeen = true, HoundsDefeated = true } })
        local rec = w.rec

        local order = {}
        for _, o in ipairs(rec.ops) do
            if o.tag == 'spawnBnpc' then
                order[#order + 1] = tostring(o.bnpcId)
            elseif o.tag == 'spawnActor' then
                order[#order + 1] = 'scout'
            end
        end

        local expectedOrder =
        {
            tostring(HOUND_BNPC_IDS[1]),
            tostring(HOUND_BNPC_IDS[2]),
            tostring(RING_BNPC_ID),
            'scout',
            tostring(COMPANION_BNPC_ID),
        }
        assert(table.concat(order, ',') == table.concat(expectedOrder, ','),
            'onCreate spawns hound 1, hound 2, the ring, the scout, then the companion; got {'
            .. table.concat(order, ',') .. '}')

        for index = 1, 3 do
            assert(rec.spawns[index].classId == nil and rec.spawns[index].displayName == nil,
                'spawn ' .. index .. ' keeps its pool class and name')
        end

        for index, hound in ipairs(w.hounds) do
            assert(opCount(rec, function(o)
                return o.tag == 'changestate' and o.actorId == hound.actorId and o.state == bahamut.actorState.ACTIVE
            end) == 1, 'hound ' .. index .. ' renders hostile')
            assert(opCount(rec, function(o) return o.tag == 'setmod' and o.actorId == hound.actorId end) == 0,
                'hound ' .. index .. ' takes no HP lock')
        end

        local companionSpawn = rec.spawns[4]
        assert(companionSpawn.bnpcId == COMPANION_BNPC_ID and companionSpawn.classId == COMPANION_CLASS_ID
            and companionSpawn.displayName == COMPANION_NICKNAME,
            'the companion spawns with the player\'s class and nickname')
        local companionId = w.companion.actorId
        assert(opCount(rec, function(o)
            return o.tag == 'changestate' and o.actorId == companionId and o.state == bahamut.actorState.PASSIVE
        end) == 1, 'the companion holds passive')
        assert(opCount(rec, function(o)
            return o.tag == 'setmod' and o.actorId == companionId and o.mod == MINIMUM_HP_LOCK and o.val == 1
        end) == 1, 'the companion is locked above 0 HP')
        assert(opCount(rec, isTag('party')) == 1 and opCount(rec, function(o)
            return o.tag == 'party' and o.actorId == companionId
        end) == 1, 'the companion alone joins the party')
        assert(opCount(rec, function(o) return o.tag == 'setmod' and o.actorId == HOOK_ID end) == 0,
            'the player takes no HP lock: a knockout fails the duty')

        assert(bahamut.enpcClass.WOUNDED_REBEL_WARRIOR == SCOUT_CLASS_ID, 'the scout is class 1001239')
        assert(#rec.spawnedActors == 1, 'the scout is the one content ENpc')
        local scout = rec.spawnedActors[1]
        assert(scout.classId == SCOUT_CLASS_ID and scout.uniqueId == 'Man402_Wounded_Rebel_Warrior'
            and approx(scout.x, SCOUT_POST.x) and approx(scout.y, SCOUT_POST.y) and approx(scout.z, SCOUT_POST.z)
            and approx(scout.rot, SCOUT_POST.rot) and scout.motionPack == 0,
            'the scout stands on her post with motion pack 0')

        assert(opCount(rec, isSetFlag('HoundsDefeated', false)) == 1 and rec.charVars.HoundsDefeated == false,
            'onCreate clears HoundsDefeated')
        assert(opCount(rec, function(o) return o.tag == 'setflag' and o.name == 'CampSceneSeen' end) == 0
            and rec.charVars.CampSceneSeen == true,
            'a relaunch keeps the camp scene seen')
        assert(opCount(rec, isTag('setcharvar')) == 0, 'onCreate writes the flag alone, no CharVar')

        local adds =
        { w.hookPlayer, w.director, w.companion, w.ring, w.scout, w.hounds[1], w.hounds[2] }
        assert(#rec.directorAdds == #adds, 'the director rosters seven members, got ' .. #rec.directorAdds)
        for index, member in ipairs(adds) do
            assert(rawequal(rec.directorAdds[index], member), 'director member ' .. index .. ' is in the pinned order')
        end

        assert(rec.ops[#rec.ops].tag == 'startContentGroup', 'the content group starts last')
        assert(opCount(rec, isTag('msg')) == 0 and opCount(rec, isTag('signal')) == 0, 'onCreate sends nothing')
    end)

    -- Guards the companionless fail: eject in place, keep journal 5.
    it('fails a run with no companion, ejecting in place', function()
        local w = makeWorld({ noCompanion = true })
        assertFail(w, 0, 'eject', 'a companionless run')
        assert(opCount(w.rec, isTag('startContentGroup')) == 0, 'a companionless run starts no group')
        local mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'a finished run ticks nothing')

        local offline = makeWorld({ noCompanion = true, hookOffline = true })
        local x, y, z, rot = pointAt(offline, 0)
        assertFail(offline, 0, 'eject', 'a companionless run before the first live tick',
            { x = x, y = y, z = z, rot = rot })
        assert(approx(x, LANDING.x) and approx(z, LANDING.z), 'the trail starts on the landing')
    end)

    -- Guards the entry: 50011, then 25018 with 30, after the transfer's own 34108.
    it('sends the entry lines once in the retail order', function()
        local w = makeWorld()
        w.tick()
        local lines = opsMatching(w.rec, isTag('msg'))
        assert(#lines == 2, 'the first tick sends exactly two lines, got ' .. #lines)
        assert(lines[1].id == TEXT_BOUND and lines[1].owner == WORLD_MASTER_ID and lines[1].logType == SYSTEM
            and lines[1].params.n == 0,
            'the duty line comes first, a bare system line')
        assert(lines[2].id == TEXT_TIME and lines[2].owner == WORLD_MASTER_ID and lines[2].logType == SYSTEM
            and lines[2].params.n == 1 and lines[2].params[1] == 30,
            'the thirty-minute clock follows')
        assert(opCount(w.rec, isMsgId(TEXT_ENTERED)) == 0, 'the entered-instance line is the transfer\'s')
        local mark = w.mark()
        w.ticks(7)
        assert(opCount(w.rec, isTag('msg'), mark) == 0, 'a later tick repeats no line')
    end)

    it('ticks nothing on a Prog other than 10', function()
        local w = makeWorld({ prog = 15 })
        local mark = w.mark()
        w.ticks(5)
        assert(#w.rec.ops == mark, 'a run under Prog 15 records nothing')
    end)

    -- Guards the start: three ticks of standing, then the cursor seated on her
    -- own spawn point, not on the trail's start.
    it('sets off three seconds after the entry lines, seated on her own position', function()
        local w = makeWorld()
        local seat = seatOf(w, COMPANION_SPAWN)
        assert(approx(seat, 3.000, 0.01), 'the spawn row sits 3 yalms along the trail, got ' .. seat)
        w.ticks(WALK_START_TICK - 1)
        assert(#companionMoves(w) == 0, 'she stands for the first three ticks')
        local mark = w.mark()
        w.tick()
        local moves = companionMoves(w, mark)
        assert(#moves == 1, 'the fourth tick moves her once')
        assertMoveAt(w, moves[1], seat + LEAD_STEP, 'the first step')
    end)

    -- Guards the lead: six yalms a tick along the polyline, with the trail's own y and facing.
    it('leads six yalms a tick with the trail\'s y and facing', function()
        local w = makeWorld()
        local seat = seatOf(w, COMPANION_SPAWN)
        w.ticks(WALK_START_TICK - 1)
        local cursor = seat
        local previous
        for step = 1, 7 do
            w.placeAlong(math.max(cursor - 5, 0), 1.5)
            local mark = w.mark()
            w.tick()
            cursor = cursor + LEAD_STEP
            local moves = companionMoves(w, mark)
            assert(#moves == 1, 'lead tick ' .. step .. ' moves her once')
            assertMoveAt(w, moves[1], cursor, 'lead tick ' .. step)
            assert(not approx(moves[1].y, w.player.positionY), 'lead tick ' .. step .. ' takes the trail\'s y')
            if previous ~= nil then
                assert(approx(horizontal(previous.x, previous.z, moves[1].x, moves[1].z), LEAD_STEP),
                    'lead tick ' .. step .. ' steps 6.0 horizontal yalms')
            end

            previous = moves[1]
        end
    end)

    it('holds while the player trails by more than 20 yalms and resumes inside it', function()
        local w = makeWorld()
        w.ticks(WALK_START_TICK - 1)
        local cursor = walkBehind(w, seatOf(w, COMPANION_SPAWN), 6, 5)
        w.placeAlong(cursor - 25, 1.5)
        local mark = w.mark()
        w.tick()
        assert(#companionMoves(w, mark) == 0, 'a player 25 behind holds her')
        w.placeAlong(cursor - 10, 1.5)
        mark = w.mark()
        w.tick()
        local moves = companionMoves(w, mark)
        assert(#moves == 1, 'a player 10 behind lets her walk')
        assertMoveAt(w, moves[1], cursor + LEAD_STEP, 'the resumed step')
    end)

    it('catches up at nine yalms a tick only past a five-yalm margin', function()
        local w = makeWorld()
        w.ticks(WALK_START_TICK - 1)
        local cursor = walkBehind(w, seatOf(w, COMPANION_SPAWN), 3, 5)
        w.placeAlong(cursor + 15, 1.5)
        local mark = w.mark()
        w.tick()
        local moves = companionMoves(w, mark)
        assert(#moves == 1, 'a player 15 ahead moves her once')
        assertMoveAt(w, moves[1], cursor + CATCH_UP_STEP, 'the catch-up step')
        cursor = cursor + CATCH_UP_STEP

        w.placeAlong(cursor + 2, 1.5)
        mark = w.mark()
        w.tick()
        moves = companionMoves(w, mark)
        assert(#moves == 1, 'a player 2 ahead moves her once')
        assertMoveAt(w, moves[1], cursor + LEAD_STEP, 'the step beside her')
    end)

    -- Guards the tie-break: beside corner 35 the legs out to corner 36 and back read within
    -- 0.5 yalms of each other, and the reading nearest her cursor wins over the first one behind her.
    it('breaks the corner-36 tie toward her cursor and keeps leading', function()
        local probe = makeWorld()
        local cursor = 429.241
        local hx, hy, hz = pointAt(probe, cursor)
        local w = makeWorld({ companionAt = { x = hx, y = hy, z = hz } })
        local seat = seatOf(w, { x = hx, z = hz })
        assert(approx(seat, cursor, 0.01), 'she is seated at 429.241, got ' .. seat)
        local ox, oz = 1925.551, -1666.065
        local first = bahamut.trail.project(w.T, ox, oz, cursor - 40, cursor + 120)
        assert(cursor - first > 20, 'the first nearest reading lies more than 20 behind her, got ' .. first)
        local _, oy = pointAt(w, first)
        w.place(ox, oz, oy)
        w.ticks(WALK_START_TICK - 1)
        local mark = w.mark()
        w.tick()
        local moves = companionMoves(w, mark)
        assert(#moves == 1, 'the player at the turn lets her walk, got ' .. #moves .. ' moves')
        assertMoveAt(w, moves[1], cursor + LEAD_STEP, 'the lead step past the tie')
    end)

    -- Guards the ring: it rides the point she was sent to this tick,
    -- and her applied position while she stands.
    it('keeps the ring on the companion\'s commanded point', function()
        local w = makeWorld()
        local ring = w.ring.actorId
        local function ringMoveIn(mark)
            local moves = opsMatching(w.rec, isMoveOf(ring), mark)
            assert(#moves == 1, 'the ring moves once a tick, got ' .. #moves)
            assert(moves[1].rot == 0 and moves[1].state == bahamut.actorState.ACTIVE, 'the ring faces 0 and stays active')
            return moves[1]
        end

        for _ = 1, WALK_START_TICK - 1 do
            local mark = w.mark()
            w.tick()
            local at = ringMoveIn(mark)
            assert(approx(at.x, COMPANION_SPAWN.x) and approx(at.y, COMPANION_SPAWN.y) and approx(at.z, COMPANION_SPAWN.z),
                'before the walk the ring stands on her')
        end

        local cursor = seatOf(w, COMPANION_SPAWN)
        for step = 1, 3 do
            w.placeAlong(math.max(cursor - 5, 0), 1.5)
            local before = { x = w.companion.positionX, z = w.companion.positionZ }
            local mark = w.mark()
            w.tick()
            cursor = cursor + LEAD_STEP
            local moved = companionMoves(w, mark)[1]
            local at = ringMoveIn(mark)
            assert(approx(at.x, moved.x) and approx(at.y, moved.y) and approx(at.z, moved.z),
                'walk tick ' .. step .. ' puts the ring on her commanded point')
            assert(not approx(at.x, before.x) or not approx(at.z, before.z),
                'walk tick ' .. step .. ' does not leave the ring on her stale handle')
        end

        w.place(LANDING.x, LANDING.z)
        local mark = w.mark()
        w.tick()
        assert(#companionMoves(w, mark) == 0, 'the player at the landing holds her')
        local at = ringMoveIn(mark)
        local x, y, z = pointAt(w, cursor)
        assert(approx(at.x, x) and approx(at.y, y) and approx(at.z, z), 'on a hold tick the ring stays on her')
    end)

    -- Guards the leash: 60 yalms from the trail still ahead of her, one
    -- warning per excursion, ten ticks to the eject.
    it('warns once beyond 60 yalms of the trail ahead of her, rewarns after a return, and ejects after ten ticks', function()
        local w = makeWorld()
        local away = { x = LANDING.x, z = LANDING.z + 70 }
        local _, offset = bahamut.trail.project(w.T, away.x, away.z)
        assert(approx(offset, 70, 0.01), 'the away point is 70 yalms from every trail point')
        local isWarning = isMsgFrom(WORLD_MASTER_ID, TEXT_LEAVING)

        w.place(away.x, away.z)
        w.tick()
        assert(opCount(w.rec, isWarning) == 1, 'the first tick away warns once')
        local warning = opsMatching(w.rec, isWarning)[1]
        assert(warning.logType == SYSTEM and warning.params.n == 0, 'the warning is a bare system line')
        w.ticks(LEASH_TICKS - 2)
        assert(opCount(w.rec, isWarning) == 1, 'ticks 2-9 away warn no more')
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'nine ticks away keep the duty')

        w.place(LANDING.x, LANDING.z)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isWarning, mark) == 0 and opCount(w.rec, isTag('contentFinished')) == 0,
            'a return clears the count silently')

        w.place(away.x, away.z)
        w.tick()
        assert(opCount(w.rec, isWarning) == 2, 'a second excursion warns again')
        w.ticks(LEASH_TICKS - 2)
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'the count restarted at the return')
        mark = w.mark()
        w.tick()
        assertFail(w, mark, 'eject', 'the leash')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'an ejected run ticks nothing')
    end)

    -- Guards the overtake: a player ahead of her on the route
    -- is never warned, however far from her, and she speeds up to follow.
    it('never ejects a player who overtakes her on the route', function()
        local probe = makeWorld()
        local hx, hy, hz = pointAt(probe, 100)
        local w = makeWorld({ companionAt = { x = hx, y = hy, z = hz } })
        local seat = seatOf(w, { x = hx, z = hz })
        assert(approx(seat, 100, 0.01), 'she is seated at 100, got ' .. seat)
        w.placeAlong(300)
        local px, _, pz = pointAt(w, 300)
        assert(horizontal(hx, hz, px, pz) > 60, 'the player is more than 60 yalms from her')
        w.ticks(WALK_START_TICK - 1)
        local cursor = seat
        for step = 1, 12 do
            local mark = w.mark()
            w.tick()
            cursor = cursor + CATCH_UP_STEP
            local moves = companionMoves(w, mark)
            assert(#moves == 1, 'catch-up tick ' .. step .. ' moves her once')
            assertMoveAt(w, moves[1], cursor, 'catch-up tick ' .. step)
        end

        assert(opCount(w.rec, isMsgId(TEXT_LEAVING)) == 0 and opCount(w.rec, isTag('contentFinished')) == 0,
            'fifteen ticks ahead of her warn and fail nothing')
    end)

    -- Guards the leash anchor: a player who falls back along the route is measured from the
    -- trail still ahead of her cursor, so standing on the trail behind her keeps no duty.
    it('measures the leash from the trail ahead of her cursor, not the route behind her', function()
        local probe = makeWorld()
        local cursor = 200
        local hx, hy, hz = pointAt(probe, cursor)
        local w = makeWorld({ companionAt = { x = hx, y = hy, z = hz } })
        local seat = seatOf(w, { x = hx, z = hz })
        assert(approx(seat, cursor, 0.01), 'she is seated at 200, got ' .. seat)
        local behind = 50
        w.placeAlong(behind)
        local px, _, pz = pointAt(w, behind)
        local _, ahead = bahamut.trail.project(w.T, px, pz, cursor, w.T.length)
        assert(ahead > 60, 'every trail point from her cursor on is more than 60 yalms away, got ' .. ahead)
        local isWarning = isMsgFrom(WORLD_MASTER_ID, TEXT_LEAVING)

        -- Her cursor is seated on the walk-start tick.
        w.ticks(WALK_START_TICK - 1)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isWarning) == 1 and opCount(w.rec, isWarning, mark) == 1,
            'the first tick measured from her seated cursor warns once')
        w.ticks(LEASH_TICKS - 2)
        assert(opCount(w.rec, isWarning) == 1, 'ticks 2-9 away warn no more')
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'nine ticks away keep the duty')
        assert(#companionMoves(w) == 0, 'a player 150 behind holds her')
        mark = w.mark()
        w.tick()
        assertFail(w, mark, 'eject', 'the leash behind her')
    end)

    -- Guards the arrival pack: 222 plus the personality position, with the
    -- retail 7/8 swap, as a SAY owned by the companion with no parameter.
    it('says pack 222 when she reaches the scout, by personality', function()
        local expected = { [1] = 222, [7] = 229, [8] = 228, [9] = 230 }
        assert(PACK_ARRIVAL == 222, 'the arrival pack opens at man402 row 222')
        for personality, textId in pairs(expected) do
            local probe = makeWorld()
            local stop = probe.T.length - 5
            local hx, hy, hz = pointAt(probe, stop - 3)
            local w = makeWorld({ personality = personality, companionAt = { x = hx, y = hy, z = hz } })
            w.placeAlong(536)
            assert(horizontal(w.player.positionX, w.player.positionZ, SCOUT_POST.x, SCOUT_POST.z) > 20,
                'the player stands beyond the arrival range')
            w.ticks(WALK_START_TICK - 1)
            assert(opCount(w.rec, function(o) return o.tag == 'msg' and o.logType == SAY end) == 0,
                'personality ' .. personality .. ' says nothing before the trail ends')
            local mark = w.mark()
            w.tick()
            local says = opsMatching(w.rec, function(o) return o.tag == 'msg' and o.logType == SAY end, mark)
            assert(#says == 1 and says[1].owner == w.companion.actorId and says[1].id == textId
                and says[1].params.n == 0,
                'personality ' .. personality .. ' says row ' .. textId .. ' from the companion with no parameter, got '
                .. tostring(says[1] and says[1].id))
            w.ticks(4)
            assert(opCount(w.rec, isSayOf(w, textId)) == 1, 'personality ' .. personality .. ' says it once')
        end
    end)

    it('says pack 222 when the player reaches the scout first', function()
        local probe = makeWorld()
        local hx, hy, hz = pointAt(probe, 300)
        local w = makeWorld({ companionAt = { x = hx, y = hy, z = hz } })
        w.placeAlong(w.T.length - 15)
        assert(approx(horizontal(w.player.positionX, w.player.positionZ, SCOUT_POST.x, SCOUT_POST.z), 15, 0.01),
            'the player stands 15 yalms from the scout')
        assert(horizontal(hx, hz, w.player.positionX, w.player.positionZ) > 60,
            'the companion is more than 60 yalms from the player')
        w.tick()
        assert(opCount(w.rec, isSayOf(w, PACK_ARRIVAL)) == 1, 'the first tick near the scout says 222')
        w.ticks(WALK_START_TICK - 2)
        local cursor = 300
        for step = 1, 4 do
            local mark = w.mark()
            w.tick()
            cursor = cursor + CATCH_UP_STEP
            local moves = companionMoves(w, mark)
            assert(#moves == 1, 'she keeps walking, tick ' .. step)
            assertMoveAt(w, moves[1], cursor, 'the catch-up toward the scout, tick ' .. step)
        end

        assert(opCount(w.rec, isSayOf(w, PACK_ARRIVAL)) == 1, 'the arrival is said once')
        assert(opCount(w.rec, isMsgId(TEXT_LEAVING)) == 0, 'the scout post is on the trail ahead of her')
    end)

    local function houndEngages(w, from)
        return opCount(w.rec, function(o)
            return o.tag == 'engage' and o.target == PLAYER_ID
                and (o.actor == w.hounds[1].actorId or o.actor == w.hounds[2].actorId)
        end, from)
    end

    local function assertBothEngage(w, from, label)
        assert(houndEngages(w, from) == 2
            and opCount(w.rec, isEngageOf(w.hounds[1].actorId, PLAYER_ID), from) == 1
            and opCount(w.rec, isEngageOf(w.hounds[2].actorId, PLAYER_ID), from) == 1,
            label .. ' sends both hounds at the player once')
    end

    it('engages the hounds ten seconds after the arrival, or at once up close or when struck', function()
        local delayed = makeWorld()
        delayed.place(nearScout(18))
        delayed.tick()
        assert(opCount(delayed.rec, isSayOf(delayed, PACK_ARRIVAL)) == 1, 'a player 18 from the scout arrives')
        delayed.tickTo(ENGAGE_DELAY_S)
        assert(houndEngages(delayed) == 0, 'the hounds stand for ten seconds')
        local mark = delayed.mark()
        delayed.tick()
        assertBothEngage(delayed, mark, 'the tenth second after the arrival')
        assert(opCount(delayed.rec, isMsgId(TEXT_LEAVING)) == 0, 'the player beside the scout is on the route')

        local close = makeWorld()
        close.place(nearScout(10))
        close.tick()
        assert(opCount(close.rec, isSayOf(close, PACK_ARRIVAL)) == 1, 'a player 10 from the scout arrives')
        assertBothEngage(close, 0, 'a player within 12 of the scout')

        local struck = makeWorld()
        struck.engineEngage(struck.hounds[1])
        struck.tick()
        assert(opCount(struck.rec, isSayOf(struck, PACK_ARRIVAL)) == 1, 'a struck hound is an arrival')
        assertBothEngage(struck, 0, 'a struck hound')
    end)

    it('says pack 231 at the first kill and 240 at the second, once each', function()
        local w = makeWorld()
        w.place(nearScout(10))
        w.tick()
        w.kill(w.hounds[1])
        w.tick()
        assert(opCount(w.rec, isSayOf(w, PACK_FIRST_KILL)) == 1, 'the first kill says 231')
        assert(opCount(w.rec, isSayOf(w, PACK_SECOND_KILL)) == 0, 'the first kill says no 240')
        assert(opCount(w.rec, isSetFlag('HoundsDefeated', true)) == 0, 'one kill sets no flag')
        w.kill(w.hounds[2])
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isSayOf(w, PACK_SECOND_KILL), mark) == 1, 'the second kill says 240')
        assert(opCount(w.rec, isSetFlag('HoundsDefeated', true), mark) == 1 and w.rec.charVars.HoundsDefeated == true,
            'the second kill sets HoundsDefeated')
        w.ticks(3)
        assert(opCount(w.rec, isSayOf(w, PACK_FIRST_KILL)) == 1 and opCount(w.rec, isSayOf(w, PACK_SECOND_KILL)) == 1,
            'each kill line is said once')
        assert(PACK_FIRST_KILL == 231 and PACK_SECOND_KILL == 240, 'the kill packs open at rows 231 and 240')

        local both = makeWorld()
        both.place(nearScout(10))
        both.tick()
        both.kill(both.hounds[1])
        both.kill(both.hounds[2])
        mark = both.mark()
        both.tick()
        local iFirst = opIndex(both.rec, isSayOf(both, PACK_FIRST_KILL), mark)
        local iSecond = opIndex(both.rec, isSayOf(both, PACK_SECOND_KILL), mark)
        assert(iFirst and iSecond and iFirst < iSecond, 'both kills in one tick say 231 then 240')
    end)

    it('raises the win six seconds after the second kill, then every five', function()
        local w = makeWorld()
        w.place(nearScout(10))
        w.tick()
        w.kill(w.hounds[1])
        w.kill(w.hounds[2])
        w.tick()
        local killedAt = w.elapsed
        w.tickTo(killedAt + SETTLE_DELAY_S - 1)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0, 'nothing for five seconds')
        w.tick()
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 1, 'the signal on the sixth')
        w.tickTo(killedAt + SETTLE_DELAY_S + SIGNAL_RESEND_S - 1)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 1, 'no repeat inside 5 s')
        w.tick()
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 2, 'a repeat 5 s on')
        w.tickTo(killedAt + SETTLE_DELAY_S + 2 * SIGNAL_RESEND_S)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 3, 'and again 5 s after that')
        assert(opCount(w.rec, isTag('contentFinished')) == 0 and opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 0,
            'the waiter, not the tick, ends the duty')
    end)

    -- Guards the engage gate: a roster empty before the hounds were sent never reads as kills.
    it('waits for the engage before an empty roster counts', function()
        local w = makeWorld()
        local mark = w.mark()
        w.kill(w.hounds[1])
        w.kill(w.hounds[2])
        w.ticks(40)
        assert(opCount(w.rec, isSayOf(w, PACK_FIRST_KILL)) == 0 and opCount(w.rec, isSayOf(w, PACK_SECOND_KILL)) == 0,
            'an unengaged empty roster says no kill line')
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0 and opCount(w.rec, isTag('setflag'), mark) == 0,
            'an unengaged empty roster raises and records nothing')
    end)

    -- Guards the hand-off at the scout: off the trail she fights beside the player
    -- and follows them, and the trail never moves her again.
    it('fights beside the player after the trail and follows them', function()
        local probe = makeWorld()
        local stop = probe.T.length - 5
        local hx, hy, hz = pointAt(probe, stop - 3)
        local w = makeWorld({ companionAt = { x = hx, y = hy, z = hz } })
        w.placeAlong(536)
        w.ticks(WALK_START_TICK)
        assert(opCount(w.rec, isSayOf(w, PACK_ARRIVAL)) == 1, 'the trail ends on the fourth tick')

        local cx, cz = w.companion.positionX, w.companion.positionZ
        local fromScout = horizontal(cx, cz, SCOUT_POST.x, SCOUT_POST.z)
        local ox = cx + (cx - SCOUT_POST.x) / fromScout * 10
        local oz = cz + (cz - SCOUT_POST.z) / fromScout * 10
        w.place(ox, oz, 22.0)
        assert(horizontal(ox, oz, SCOUT_POST.x, SCOUT_POST.z) > 12, 'the player stands beyond the engage range')
        local mark = w.mark()
        w.tick()
        local moves = companionMoves(w, mark)
        assert(#moves == 1, 'after the trail she makes one move a tick, got ' .. #moves)
        local dx, dz = (ox - cx) / 10, (oz - cz) / 10
        assert(approx(moves[1].x, cx + dx * RUN_STEP) and approx(moves[1].z, cz + dz * RUN_STEP)
            and approx(moves[1].y, 22.0) and approx(moves[1].rot, math.atan2(dx, dz)),
            'with no hostile she steps 6.8 toward the player')
        assert(opCount(w.rec, function(o) return o.tag == 'engage' and o.actor == w.companion.actorId end) == 0,
            'with no hostile she engages nothing')

        local stopX, stopY, stopZ = pointAt(w, stop)
        w.companion.positionX, w.companion.positionY, w.companion.positionZ = stopX, stopY, stopZ
        local hound = w.hounds[2]
        w.place(hound.positionX + 3, hound.positionZ)
        w.engineEngage(hound)
        mark = w.mark()
        w.tick()
        local engages = opsMatching(w.rec, function(o) return o.tag == 'engage' and o.actor == w.companion.actorId end, mark)
        assert(#engages == 1 and (engages[1].target == w.hounds[1].actorId or engages[1].target == hound.actorId),
            'an engaged hound within 15 of the player draws her')
        assert(#companionMoves(w, mark) == 0, 'the engaged companion takes no trail or follow step')
    end)

    -- Guards the finishing tick: the trail's last step is her one move that tick, and the ring rides it.
    it('moves her once, to the stop, on the tick the trail finishes', function()
        local probe = makeWorld()
        local stop = probe.T.length - 5
        local seat = stop - 3
        local hx, hy, hz = pointAt(probe, seat)
        local w = makeWorld({ companionAt = { x = hx, y = hy, z = hz } })
        w.placeAlong(seat - 15, 1.5)
        assert(horizontal(hx, hz, w.player.positionX, w.player.positionZ) > 5,
            'the player stands beyond her follow distance')
        w.ticks(WALK_START_TICK - 1)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isSayOf(w, PACK_ARRIVAL), mark) == 1, 'the trail finishes this tick')
        local moves = companionMoves(w, mark)
        assert(#moves == 1, 'the finishing tick moves her once, got ' .. #moves)
        assertMoveAt(w, moves[1], stop, 'the finishing step')
        local rings = opsMatching(w.rec, isMoveOf(w.ring.actorId), mark)
        local x, y, z = pointAt(w, stop)
        assert(#rings == 1 and approx(rings[1].x, x) and approx(rings[1].y, y) and approx(rings[1].z, z),
            'the ring rides to the stop with her')
    end)

    it('reminds at 20, 10 and 5 minutes and 30 seconds left, once each, and fails at the wall', function()
        local w = makeWorld()
        local function reminders(id, value)
            return opCount(w.rec, isTimeLeft(id, value))
        end
        local schedule =
        {
            { second = 600,               id = TEXT_TIME,    value = 20 },
            { second = 1200,              id = TEXT_TIME,    value = 10 },
            { second = 1500,              id = TEXT_TIME,    value = 5 },
            { second = DUTY_LIMIT_S - 30, id = TEXT_SECONDS, value = 30 },
        }
        for _, step in ipairs(schedule) do
            w.tickTo(step.second - 1)
            assert(reminders(step.id, step.value) == 0, step.id .. ' (' .. step.value .. ') waits for '
                .. step.second .. ' s')
            w.tick()
            assert(reminders(step.id, step.value) == 1, step.id .. ' (' .. step.value .. ') fires at '
                .. step.second .. ' s')
        end

        w.tickTo(DUTY_LIMIT_S - 1)
        for _, step in ipairs(schedule) do
            assert(reminders(step.id, step.value) == 1, step.id .. ' (' .. step.value .. ') fires once')
        end

        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'the duty runs to its wall')
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, 'eject', 'the timeout')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'the fail runs once')
    end)

    it('fails a knockout without an eject', function()
        local w = makeWorld()
        w.ticks(3)
        w.dead = true
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, 'ko', 'the knockout')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'a failed run ticks nothing')
    end)

    it('runs the finisher once on abort', function()
        local w = makeWorld()
        w.ticks(2)
        local mark = w.mark()
        w.abort()
        assertFail(w, mark, 'eject', 'the abort')
        mark = w.mark()
        w.abort()
        assert(#w.rec.ops == mark, 'a second abort records nothing')
        w.ticks(3)
        assert(#w.rec.ops == mark, 'an aborted run ticks nothing')
    end)

    -- Guards the route literal: 48 navmesh corners without the spur to
    -- the marker, from the landing to the scout's post.
    it('walks a 562.51-yalm trail that ends on the scout\'s post', function()
        local w = makeWorld()
        local trail = bahamut.dutyTrails.ofMenTheySing
        assert(#trail == 48, 'the trail has 48 corners, got ' .. #trail)
        assert(approx(w.T.length, 562.514), 'the trail is 562.514 horizontal yalms, got ' .. w.T.length)
        assert(approx(trail[1].x, LANDING.x) and approx(trail[1].y, LANDING.y) and approx(trail[1].z, LANDING.z),
            'the trail starts on the landing')
        local last = trail[#trail]
        assert(approx(last.x, SCOUT_POST.x) and approx(last.y, SCOUT_POST.y) and approx(last.z, SCOUT_POST.z),
            'the trail ends on the scout\'s post')
    end)
end)
