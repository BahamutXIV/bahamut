-----------------------------------
-- Spec: Futures Perfect Field
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/quest_text.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/action.lua')
dofile('scripts/enum/modifier.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/data/duty_trails.lua')
dofile('scripts/utils/utils.lua')
dofile('scripts/globals/trail.lua')

local ZONE = bahamut.zone.MOR_DHONA
local PLAYER_ID = 40001 -- the area:getPlayers() roster entry and the hook player share the actor id
local HOOK_ID = PLAYER_ID
local WORLD_MASTER_ID = 1000
local PLAYER_MAX_HP = 2400
local PLAYER_MAX_MP = 900
local COMPANION_CLASS_ID = 1070005
local COMPANION_NICKNAME = 'Corwin'

local text =
{
    BOUND = bahamut.gameMessage.BOUND_BY_DUTY,
    UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY,
    TIME = bahamut.gameMessage.TIME_REMAINING,
    ENTERED = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE,
    LEAVING = bahamut.gameMessage.LEAVING_INSTANCE,
    LEFT = bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE,
    KO = bahamut.gameMessage.DUTY_FAILED_KO,
    RETURN = bahamut.gameMessage.M25_SELECT_RETURN_OPTION_MAIN_MENU,
    FAILED = bahamut.gameMessage.M51_OBJECTIVES_FAILED,
    TRACK = bahamut.gameMessage.TRACK_TARGET,
    DEFEAT_GROUP = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP,
    CANNON_HINT = bahamut.gameMessage.USE_ENEMY_COMMAND,
    FLEE = bahamut.gameMessage.M50_ENEMY_ATTEMPTING_FLEE,
    -- worldMaster rows the message enum does not pin.
    SECONDS = 25019,
    JOURNAL = 25116,
}
local SYSTEM = bahamut.messageType.SYSTEM

local CENTURION_NAME = 3207001
local JUGGERNAUT_NAME = 3202401
local MAGITEK_CANNON = 23224
local MARKER_CLASS_ID = 1080056
local MINIMUM_HP_LOCK = bahamut.modifier.MINIMUM_HP_LOCK
local MOVEMENT_SPEED = bahamut.modifier.MOVEMENT_SPEED

local AMBUSH_SIGNAL = 'man406ImperialsCornered'
local WIN_SIGNAL = bahamut.instance.outcomes.SimpleContentMan40602.winSignal

local timing =
{
    DUTY_LIMIT_S = 30 * 60,
    WALK_START_TICK = 4,
    TRAIL_STEP = 4.5,
    FLEE_STEP = 4.0,
    SIGNAL_RESEND_S = 5,
    LEASH_TICKS = 10,
    CANNON_WINDUP_S = 27,
    CANNON_IMPACT_S = 35,
    CANNON_CADENCE_S = 50,
    CANNON_HINT_S = 5,
}

local spawn = bahamut.battleNpcSpawn.MOR_DHONA
local CENTURION_BNPC_ID = spawn.IMPERIAL_CENTURION_1
local HOPLOMACHUS_BNPC = spawn.IMPERIAL_HOPLOMACHUS_1
local SAGITTARIUS_BNPC = spawn.IMPERIAL_SAGITTARIUS_2
local JUGGERNAUT_BNPC_ID = spawn.IMPERIAL_JUGGERNAUT_1
local RING_BNPC_ID = spawn.CONTENT_PRIVATE_AREA_RANGE_1
local ECHO_RING_BNPC_ID = spawn.CONTENT_PRIVATE_AREA_RANGE_2

-- The private spawn rows' member numbers and points (data/zones/mor_dhona/mobs.yaml).
local SPAWN_ROWS =
{
    [CENTURION_BNPC_ID] = { member = 0, x = -208.597, y = 19.352, z = -691.408, hostile = true },
    [HOPLOMACHUS_BNPC] = { member = 1, x = -213.322, y = 19.143, z = -689.771, hostile = true },
    [SAGITTARIUS_BNPC] = { member = 2, x = -210.960, y = 19.248, z = -690.589, hostile = true },
    [JUGGERNAUT_BNPC_ID] = { member = 3, x = 188.595, y = 43.948, z = -640.177, hostile = true, joinsLater = true },
    [RING_BNPC_ID] = { member = 4, x = -208.597, y = 19.352, z = -691.408, hostile = false },
    [ECHO_RING_BNPC_ID] = { member = 5, x = 265.470, y = 56.408, z = -799.867, hostile = false },
}

local FIELD_LANDING = { x = -218.470, y = 18.542, z = -666.627, rot = -2.817 }
local CAMP_MARKER = { x = -219.000, y = 18.803, z = -680.000 }

-- MakeContentBattleNpcActorId with instance slot 0 packs the member in the low byte.
local function contentNpcActorId(member)
    return 1073741824 + (ZONE * 524288) + 0x40000 + member
end

-- MakeContentSpawnActorId packs the per-dispatch spawnActor ordinal above 0x80.
local function contentSpawnActorId(ordinal)
    return 1073741824 + (ZONE * 524288) + 0x40000 + 0x80 + ordinal
end

local function approx(a, b, eps)
    return type(a) == 'number' and type(b) == 'number' and math.abs(a - b) <= (eps or 0.001)
end

local function isTag(tag) return function(o) return o.tag == tag end end
local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
local function isAreaMsg(id) return function(o) return o.tag == 'msg' and o.via == 'area' and o.id == id end end
local function isPlayerMsg(id) return function(o) return o.tag == 'msg' and o.via == 'player' and o.id == id end end
local function isAttention(id) return function(o) return o.tag == 'attention' and o.id == id end end
local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
local function isMoveOf(actorId) return function(o) return o.tag == 'moveto' and o.actorId == actorId end end
local function isClearEnmityOf(actorId) return function(o) return o.tag == 'clearenmity' and o.actorId == actorId end end
local function isEngageOf(actorId, target)
    return function(o) return o.tag == 'engage' and o.actor == actorId and o.target == target end
end
local function isSetModOf(actorId, mod, val)
    return function(o) return o.tag == 'setmod' and o.actorId == actorId and o.mod == mod and o.val == val end
end
local function isTimeLeft(id, value)
    return function(o) return o.tag == 'msg' and o.via == 'area' and o.id == id and o.params[1] == value end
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

-- A spawn handle answers only changeState, setMod and moveTo in its own dispatch.
local function makeSpawnHandle(id, rec)
    local a = { actorId = id }
    a.setMod = function(self, mod, val)
        rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
    end
    a.changeState = function(self, state)
        rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
    end
    a.moveTo = function(self, x, y, z, rot, state)
        rec.ops[#rec.ops + 1] = { tag = 'moveto', actorId = self.actorId, x = x, y = y, z = z, rot = rot, state = state }
    end
    return a
end

-- A roster handle from area:getMobs() or area:getAllies(). moveTo records the command and the
-- engine applies it after the tick, so the handle keeps the last applied position for the rest
-- of the tick. _enmity is the engine's enmity table and _engaged the combatEngaged mirror isEngaged
-- reads. The world copies one onto the other after each tick.
local function makeRosterHandle(id, rec, post, moving)
    local a = { actorId = id }
    a.positionX, a.positionY, a.positionZ = post.x, post.y, post.z
    a._enmity = false
    a._engaged = false
    a.isEngaged = function(self) return self._engaged == true end
    a.setMod = function(self, mod, val)
        rec.ops[#rec.ops + 1] = { tag = 'setmod', actorId = self.actorId, mod = mod, val = val }
    end
    a.setMobMod = function(self, mod, val)
        rec.ops[#rec.ops + 1] = { tag = 'setmobmod', actorId = self.actorId, mod = mod, val = val }
    end
    a.changeState = function(self, state)
        rec.ops[#rec.ops + 1] = { tag = 'changestate', actorId = self.actorId, state = state }
    end
    a.moveTo = function(self, x, y, z, rot, state)
        rec.ops[#rec.ops + 1] = { tag = 'moveto', actorId = self.actorId, x = x, y = y, z = z, rot = rot, state = state }
        self._pending = { x = x, y = y, z = z }
    end
    a.clearEnmity = function(self)
        self._enmity = false
        rec.ops[#rec.ops + 1] = { tag = 'clearenmity', actorId = self.actorId }
    end
    a.setAttackable = function(self, value)
        rec.ops[#rec.ops + 1] = { tag = 'setattackable', actorId = self.actorId, value = value }
    end
    a.useSkillAt = function(self, skill, x, y, z, windup)
        rec.ops[#rec.ops + 1] =
        { tag = 'useskillat', actorId = self.actorId, skill = skill, x = x, y = y, z = z, windup = windup }
    end
    -- bahamut.ally.engageTarget calls these with a dot.
    a.engage = function(target)
        rec.ops[#rec.ops + 1] = { tag = 'engage', actor = a.actorId, target = target and target.actorId }
        a._enmity = true
    end
    a.enmityContainer = { addBaseEnmity = function(_target) end }
    moving[#moving + 1] = a
    return a
end

local function loadInto(env, path)
    local chunk, err = loadfile(path)
    assert(chunk, 'failed to loadfile ' .. path .. ': ' .. tostring(err))
    setfenv(chunk, env)
    return chunk()
end

-- The default world is a landed run at Prog 20: the trio and the ring on their spawn rows and
-- the player on the landing. opts.contentPath and opts.contentName load another content file.
local function makeWorld(opts)
    opts = opts or {}
    local contentPath = opts.contentPath or 'scripts/instances/quests/Mor_Dhona/Futures_Perfect.lua'
    local contentName = opts.contentName or 'SimpleContentMan40602'
    local landing = opts.landing or FIELD_LANDING
    local rec =
    {
        ops = {},
        spawns = {},
        spawnHandles = {},
        directorAdds = {},
        spawnedActors = {},
        charVars = opts.charVars or {},
        prog = opts.prog or 20,
        ordinal = 0,
    }

    local env = {}
    env._G = env
    for _, name in ipairs(
        {
            'pairs', 'ipairs', 'tostring', 'tonumber', 'type', 'next',
            'select', 'string', 'table', 'math', 'coroutine',
            'error', 'assert', 'pcall', 'xpcall', 'setmetatable',
            'getmetatable', 'rawget', 'rawset', 'rawequal', 'unpack',
        }) do
        env[name] = _G[name]
    end

    env.print = function() end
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
        modifier = bahamut.modifier,
        mobModifier = bahamut.mobModifier,
        action = bahamut.action,
        displayName = bahamut.displayName,
    }
    env.bahamut.utils = bahamut.utils
    -- The real attentionMessage and engageTarget, bound to this world.
    loadInto(env, 'scripts/globals/events.lua')
    loadInto(env, 'scripts/globals/ally.lua')

    local area = { runId = 1, _players = {}, _mobs = {}, _allies = {}, _finished = false }
    local moving = {}
    local pendingMobs = {}
    local roster = {}

    local worldManager = {}
    worldManager.spawnBattleNpcById = function(bnpcId, spawnArea, classId, displayName)
        assert(type(bnpcId) == 'number',
            'spawnBattleNpcById needs a pinned battle npc id; is battle_npc_spawn.lua regenerated?')
        rec.spawns[#rec.spawns + 1] = { bnpcId = bnpcId, area = spawnArea, classId = classId, displayName = displayName }
        rec.ops[#rec.ops + 1] = { tag = 'spawnBnpc', bnpcId = bnpcId }
        if opts.noCenturion and bnpcId == CENTURION_BNPC_ID then
            return nil
        end

        local row = SPAWN_ROWS[bnpcId]
        assert(row ~= nil, 'the field spawns only its own rows, got ' .. tostring(bnpcId))
        local id = contentNpcActorId(row.member)
        local handle = makeSpawnHandle(id, rec)
        local entry = makeRosterHandle(id, rec, row, moving)
        rec.spawnHandles[bnpcId] = handle
        roster[bnpcId] = entry
        if row.joinsLater then
            pendingMobs[#pendingMobs + 1] = entry
        elseif row.hostile then
            area._mobs[#area._mobs + 1] = entry
        else
            area._allies[#area._allies + 1] = entry
        end

        return handle
    end
    worldManager.warpToPublicArea = function(_self, actor, x, y, z, rot)
        rec.ops[#rec.ops + 1] =
        { tag = 'warpPublic', actorId = actor and actor.actorId, x = x, y = y, z = z, rot = rot }
    end
    worldManager.despawnActor = function(_self, actorId)
        rec.ops[#rec.ops + 1] = { tag = 'despawn', actorId = actorId }
    end

    env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
    env.getWorldManager = function() return worldManager end
    env.sendSignal = function(name)
        rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
    end

    local w =
    {
        rec = rec,
        area = area,
        dead = false,
        elapsed = 0,
        privateArea = contentName,
        roster = roster,
    }

    local function ownerId(owner)
        return type(owner) == 'table' and owner.actorId or owner
    end

    -- The hook's full player handle is the quest surface. As the engine's player descriptor, it
    -- reads its point only through getPos, indexed from 0, while positionX and the facing are fields of
    -- the roster entry alone.
    local hookPos = { x = 0, y = 0, z = 0, rot = 0 }
    local hookPlayer =
    {
        actorId = HOOK_ID,
        mpMax = PLAYER_MAX_MP,
    }
    if not opts.hookOffline then
        hookPos.x, hookPos.y, hookPos.z, hookPos.rot = landing.x, landing.y, landing.z, landing.rot
    end

    hookPlayer.getPos = function()
        return { [0] = hookPos.x, [1] = hookPos.y, [2] = hookPos.z, [3] = hookPos.rot }
    end

    hookPlayer.isDead = function() return w.dead end
    hookPlayer.getPrivateArea = function()
        if w.privateArea == nil then
            return nil
        end

        return { name = w.privateArea, type = 1 }
    end
    hookPlayer.getMaxHP = function() return PLAYER_MAX_HP end
    hookPlayer.setHP = function(self, hp)
        rec.ops[#rec.ops + 1] = { tag = 'sethp', actorId = self.actorId, val = hp }
    end
    hookPlayer.setMP = function(self, mp)
        rec.ops[#rec.ops + 1] = { tag = 'setmp', actorId = self.actorId, val = mp }
    end
    hookPlayer.disengage = function(self)
        rec.ops[#rec.ops + 1] = { tag = 'disengage', actorId = self.actorId }
    end
    hookPlayer.sendGameMessage = function(_self, owner, id, logType, ...)
        rec.ops[#rec.ops + 1] =
        {
            tag = 'msg',
            via = 'player',
            owner = ownerId(owner),
            id = id,
            logType = logType,
            params = { n = select('#', ...), ... },
        }
    end
    hookPlayer.sendUserData = function(_self, kind, owner, text, id, ...)
        rec.ops[#rec.ops + 1] =
        {
            tag = 'attention',
            kind = kind,
            owner = ownerId(owner),
            text = text,
            id = id,
            params = { n = select('#', ...), ... },
        }
    end
    hookPlayer.getSNpcActorClassId = function() return COMPANION_CLASS_ID end
    hookPlayer.getSNpcNickname = function() return COMPANION_NICKNAME end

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
            }
        end,
    }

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
        {
            tag = 'msg',
            via = 'area',
            owner = ownerId(owner),
            id = id,
            logType = logType,
            params = { n = select('#', ...), ... },
        }
    end
    area.contentFinished = function(self)
        self._finished = true
        rec.ops[#rec.ops + 1] = { tag = 'contentFinished' }
    end
    -- The ordinal counts per dispatch, so every mid-duty spawn takes ordinal 1.
    area.spawnActor = function(_self, classId, uniqueId, x, y, z, rot, motionPack, displayName)
        rec.ordinal = rec.ordinal + 1
        local actorId = contentSpawnActorId(rec.ordinal)
        rec.spawnedActors[#rec.spawnedActors + 1] =
        {
            actorId = actorId,
            classId = classId,
            uniqueId = uniqueId,
            x = x,
            y = y,
            z = z,
            rot = rot,
            motionPack = motionPack,
            displayName = displayName,
        }
        rec.ops[#rec.ops + 1] =
        {
            tag = 'spawnActor',
            actorId = actorId,
            classId = classId,
            uniqueId = uniqueId,
            x = x,
            y = y,
            z = z,
            rot = rot,
            motionPack = motionPack,
        }
        return { actorId = actorId }
    end
    area.getContentDirector = function() return director end

    bahamut.test.content.load(env)
    local content = loadInto(env, contentPath)
    assert(type(content) == 'table' and type(content.onUpdate) == 'function',
        'the content chunk returns a table with onUpdate')

    content.onCreate(hookPlayer, area, director)

    local player = { actorId = PLAYER_ID, positionX = hookPos.x, positionY = hookPos.y, positionZ = hookPos.z, rotation = hookPos.rot }
    area._players = { player }

    w.content, w.hookPlayer, w.director, w.player = content, hookPlayer, director, player
    w.hookPos = hookPos
    if opts.contentPath == nil then
        w.T = bahamut.trail.new(bahamut.dutyTrails.futuresPerfectField)
    end

    w.centurion = roster[CENTURION_BNPC_ID]
    w.hoplomachus = roster[HOPLOMACHUS_BNPC]
    w.sagittarius = roster[SAGITTARIUS_BNPC]
    w.ring = roster[RING_BNPC_ID]
    w.juggernaut = function() return roster[JUGGERNAUT_BNPC_ID] end
    w.setProg = function(prog) rec.prog = prog end
    -- The roster entry and the hook handle are the same player.
    w.place = function(x, z, y, rot)
        player.positionX, player.positionY, player.positionZ = x, y or landing.y, z
        hookPos.x, hookPos.y, hookPos.z = x, y or landing.y, z
        if rot ~= nil then
            player.rotation, hookPos.rot = rot, rot
        end
    end
    w.placeAlong = function(distance)
        local x, y, z = bahamut.trail.pointAt(w.T, distance)
        w.place(x, z, y)
    end
    w.offline = function()
        w.place(0, 0, 0)
    end
    w.tick = function()
        w.elapsed = w.elapsed + 1
        rec.ordinal = 0
        if not area._finished then
            content.onUpdate(hookPlayer, area)
        end

        for _, handle in ipairs(moving) do
            if handle._pending ~= nil then
                handle.positionX, handle.positionY, handle.positionZ = handle._pending.x, handle._pending.y,
                    handle._pending.z
                handle._pending = nil
            end

            handle._engaged = handle._enmity
        end

        for _, entry in ipairs(pendingMobs) do
            area._mobs[#area._mobs + 1] = entry
        end

        pendingMobs = {}
    end
    w.ticks = function(count)
        for _ = 1, count do w.tick() end
    end
    w.tickTo = function(second)
        while w.elapsed < second do w.tick() end
    end
    -- An engagement the engine starts on its own, as when the player strikes an imperial.
    w.engineEngage = function(actor)
        actor._enmity = true
        actor._engaged = true
    end
    -- A defeated roster member drops out of area:getMobs().
    w.kill = function(actor)
        for index, mob in ipairs(area._mobs) do
            if mob == actor then
                table.remove(area._mobs, index)
                return
            end
        end
    end
    w.revive = function(actor)
        area._mobs[#area._mobs + 1] = actor
    end
    w.leave = function(name)
        w.privateArea = name
    end
    w.abort = function() content.onAbort(hookPlayer, area, director) end
    w.mark = function() return #rec.ops end
    w.setFlag = function(name, value) rec.charVars[name] = value end

    -- Walks the trio to the trail end with the player a few yalms behind the file. Returns the
    -- elapsed second of the tick the walk finished on.
    w.toTrailEnd = function()
        local cursor = 5.0
        while true do
            w.placeAlong(math.max(cursor - 8, 0))
            local mark = w.mark()
            w.tick()
            if opCount(rec, isMoveOf(w.centurion.actorId), mark) > 0 then
                cursor = math.min(cursor + timing.TRAIL_STEP, w.T.length)
                if cursor >= w.T.length then
                    return w.elapsed
                end
            end
        end
    end
    -- MAN40625 has played: the next tick opens the fight. Returns the mark before that tick.
    w.openFight = function()
        w.setFlag('AmbushSeen', true)
        local mark = w.mark()
        w.tick()
        w.fightAt = w.elapsed
        return mark
    end
    return w
end

local function pointAt(follower, distance)
    return bahamut.trail.pointAt(follower, distance)
end

local function horizontal(ax, az, bx, bz)
    return bahamut.utils.horizontalDistance(ax, az, bx, bz)
end

local function trailEnd(w)
    local trail = bahamut.dutyTrails.futuresPerfectField
    return trail[#trail]
end

local function fleeEnd(w)
    local flee = bahamut.dutyTrails.futuresPerfectFlee
    return flee[#flee]
end

-- A landed run walked to the trail end and into the fight. opts.onlineAt holds the player
-- offline until that second, which shifts the whole run.
local function fightWorld(opts)
    opts = opts or {}
    local w = makeWorld(opts)
    if opts.onlineAt ~= nil then
        w.offline()
        w.tickTo(opts.onlineAt - 1)
    end

    w.toTrailEnd()
    w.openFight()
    return w
end

-- Puts the centurion so far from the withdrawal's first corner that the flight opened at the
-- first impact (fight + 35) finishes gap seconds later, kills both escorts ten seconds before
-- that impact and parks the player on the withdrawal's end. Returns the flight's second.
local function reachFlee(w, gap)
    local fleeAt = w.fightAt + timing.CANNON_IMPACT_S
    w.tickTo(fleeAt - 11)
    w.kill(w.hoplomachus)
    w.kill(w.sagittarius)
    w.tickTo(fleeAt - 1)
    local first = bahamut.dutyTrails.futuresPerfectFlee[1]
    local d = timing.FLEE_STEP * gap - 122.577 - 0.5
    w.centurion.positionX, w.centurion.positionY, w.centurion.positionZ = first.x - d, first.y, first.z
    local finish = fleeEnd(w)
    w.place(finish.x, finish.z, finish.y)
    w.tick()
    return fleeAt
end

-- Every eject keeps journal 15 and prints 50012 then 34110 before it warps the player. A
-- knockout prints 25020, 25005 and 51028 before 50012 and warps no one.
local function assertFail(w, from, variant, label, expectedWarp)
    local rec = w.rec
    local iUnbound = opIndex(rec, isAreaMsg(text.UNBOUND), from)
    local iLeft = opIndex(rec, isAreaMsg(text.LEFT), from)
    local iFinished = opIndex(rec, isTag('contentFinished'), from)
    local iWarp = opIndex(rec, isTag('warpPublic'), from)
    assert(iUnbound and iFinished and iUnbound < iFinished, label .. ' unbinds, then closes the content')
    assert(rec.ops[iUnbound].owner == WORLD_MASTER_ID and rec.ops[iUnbound].logType == SYSTEM
        and rec.ops[iUnbound].params.n == 0,
        label .. ' unbinds with a plain world-master system line')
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
            label .. ' ejects the starter at (' .. expected.x .. ', ' .. expected.y .. ', '
            .. expected.z .. ', ' .. expected.rot .. '), got (' .. tostring(warp.x) .. ', ' .. tostring(warp.y)
            .. ', ' .. tostring(warp.z) .. ', ' .. tostring(warp.rot) .. ')')
        assert(opCount(rec, isMsgId(text.KO), from) == 0, label .. ' prints no knockout line')
    else
        local iKo = opIndex(rec, isAreaMsg(text.KO), from)
        local iReturn = opIndex(rec, isAreaMsg(text.RETURN), from)
        local iFailed = opIndex(rec, isPlayerMsg(text.FAILED), from)
        assert(iKo and iReturn and iFailed and iKo < iReturn and iReturn < iFailed and iFailed < iUnbound,
            label .. ' keeps the order 25020, 25005, 51028, 50012')
        assert(opCount(rec, isAttention(text.FAILED), from) == 1, label .. ' shows the failure banner')
        assert(iLeft == nil and iWarp == nil, label .. ' prints no 34110 and ejects no one')
    end

    assert(opCount(rec, isMsgId(text.JOURNAL), from) == 0, label .. ' prints no journal line')
    assert(opCount(rec, isTag('setphase'), from) == 0, label .. ' writes no journal phase')
    assert(opCount(rec, function(o) return o.tag == 'setflag' and o.name == 'Prog' end) == 0,
        label .. ' never writes the Prog')
    assert(opCount(rec, isTag('contentFinished')) == 1, label .. ' closes the content once')
end

describe('SimpleContentMan40602 field onUpdate contract', function()
    -- Guards the roster: the trio by pin, each rendered hostile and locked, then the ring, with
    -- AmbushSeen reset and a kept CampSceneSeen.
    it('onCreate spawns the trio and the ring, locks the trio and resets the ambush', function()
        local w = makeWorld({ charVars = { AmbushSeen = true, CampSceneSeen = true } })
        local rec = w.rec
        local order = {}
        for _, o in ipairs(rec.ops) do
            if o.tag == 'spawnBnpc' then
                order[#order + 1] = tostring(o.bnpcId)
            end
        end

        local expectedOrder =
        {
            tostring(CENTURION_BNPC_ID),
            tostring(HOPLOMACHUS_BNPC),
            tostring(SAGITTARIUS_BNPC),
            tostring(RING_BNPC_ID),
        }
        assert(table.concat(order, ',') == table.concat(expectedOrder, ','),
            'onCreate spawns the centurion, the hoplomachus, the sagittarius, then the ring; got {'
            .. table.concat(order, ',') .. '}')
        assert(CENTURION_BNPC_ID == 190530 and HOPLOMACHUS_BNPC == 190531 and SAGITTARIUS_BNPC == 190532
            and JUGGERNAUT_BNPC_ID == 190533 and RING_BNPC_ID == 190534,
            'the field spawns are pinned 190530-190534')
        for index = 1, #rec.spawns do
            assert(rec.spawns[index].classId == nil and rec.spawns[index].displayName == nil,
                'spawn ' .. index .. ' keeps its pool class and name')
        end

        for _, imperial in ipairs({ w.centurion, w.hoplomachus, w.sagittarius }) do
            assert(opCount(rec, function(o)
                return o.tag == 'changestate' and o.actorId == imperial.actorId and o.state == bahamut.actorState.ACTIVE
            end) == 1, 'imperial ' .. imperial.actorId .. ' renders hostile')
            assert(opCount(rec, isSetModOf(imperial.actorId, MINIMUM_HP_LOCK, 1)) == 1,
                'imperial ' .. imperial.actorId .. ' is locked above 0 HP')
        end

        assert(opCount(rec, function(o) return o.tag == 'setmod' and o.actorId == w.ring.actorId end) == 0,
            'the ring takes no modifier')
        assert(#rec.spawnedActors == 0, 'onCreate spawns no content ENpc')
        assert(opCount(rec, function(o) return o.tag == 'setflag' and o.name == 'AmbushSeen' and o.value == false end) == 1
            and rec.charVars.AmbushSeen == false, 'onCreate resets AmbushSeen')
        assert(opCount(rec, function(o) return o.tag == 'setflag' and o.name == 'CampSceneSeen' end) == 0
            and rec.charVars.CampSceneSeen == true, 'a relaunch keeps the camp scene seen')

        local adds = { w.hookPlayer, w.director }
        assert(#rec.directorAdds == 6, 'the director rosters six members, got ' .. #rec.directorAdds)
        for index, member in ipairs(adds) do
            assert(rawequal(rec.directorAdds[index], member), 'director member ' .. index .. ' is in the pinned order')
        end

        for index, bnpcId in ipairs({ CENTURION_BNPC_ID, HOPLOMACHUS_BNPC, SAGITTARIUS_BNPC, RING_BNPC_ID }) do
            assert(rawequal(rec.directorAdds[index + 2], rec.spawnHandles[bnpcId]),
                'director member ' .. (index + 2) .. ' is spawn ' .. bnpcId)
        end

        assert(rec.ops[#rec.ops].tag == 'startContentGroup', 'the content group starts last')
        assert(opCount(rec, isTag('msg')) == 0 and opCount(rec, isTag('signal')) == 0, 'onCreate sends nothing')
    end)

    -- Guards the data-fault path: an eject from onCreate would race the quest's own content warp.
    it('leaves a run with no centurion inert until its owner leaves', function()
        local w = makeWorld({ noCenturion = true })
        local rec = w.rec
        assert(opCount(rec, isTag('msg')) == 0 and opCount(rec, isTag('warpPublic')) == 0
            and opCount(rec, isTag('contentFinished')) == 0,
            'a centurionless run neither speaks, warps nor finishes')
        assert(#rec.directorAdds == 0 and opCount(rec, isTag('startContentGroup')) == 0,
            'a centurionless run rosters no director member and starts no group')
        local mark = w.mark()
        w.ticks(5)
        assert(#rec.ops == mark, 'five ticks inside do nothing')
        w.leave(nil)
        w.tick()
        assert(opCount(rec, isTag('contentFinished')) == 1 and #rec.ops == mark + 1,
            'the owner\'s exit ends the run once')
        assert(opCount(rec, isTag('msg')) == 0 and opCount(rec, isTag('warpPublic')) == 0,
            'the run still neither speaks nor warps')
    end)

    -- Guards the entry: 50011, then each objective as a log line and a banner, after the
    -- transfer's own 34108.
    it('sends the entry lines once in the retail order', function()
        local w = makeWorld()
        w.tick()
        local lines = opsMatching(w.rec, function(o) return o.tag == 'msg' or o.tag == 'attention' end)
        assert(#lines == 5, 'the first tick sends five entries, got ' .. #lines)
        assert(lines[1].via == 'area' and lines[1].id == text.BOUND and lines[1].owner == WORLD_MASTER_ID
            and lines[1].logType == SYSTEM and lines[1].params.n == 0,
            'the duty line comes first, a bare system line')
        assert(lines[2].tag == 'msg' and lines[2].via == 'player' and lines[2].id == text.TRACK
            and lines[2].owner == WORLD_MASTER_ID and lines[2].logType == SYSTEM
            and lines[2].params.n == 2 and lines[2].params[1] == CENTURION_NAME and lines[2].params[2] == 1,
            'the track objective follows as a log line on the centurion')
        assert(lines[3].tag == 'attention' and lines[3].kind == 'attention' and lines[3].id == text.TRACK
            and lines[3].params.n == 2 and lines[3].params[1] == CENTURION_NAME and lines[3].params[2] == 1,
            'and as a banner')
        assert(lines[4].tag == 'msg' and lines[4].via == 'player' and lines[4].id == text.TIME
            and lines[4].params.n == 1 and lines[4].params[1] == 30,
            'the thirty-minute clock follows as a log line')
        assert(lines[5].tag == 'attention' and lines[5].id == text.TIME and lines[5].params.n == 1
            and lines[5].params[1] == 30, 'and as a banner')
        assert(text.TRACK == 51019 and CENTURION_NAME == bahamut.displayName.IMPERIAL_CENTURION_3207001,
            'the track objective is row 51019 on display 3207001')
        assert(opCount(w.rec, isMsgId(text.ENTERED)) == 0, 'the entered-instance line is the transfer\'s')
        local mark = w.mark()
        w.ticks(7)
        assert(opCount(w.rec, function(o) return o.tag == 'msg' or o.tag == 'attention' end, mark) == 0,
            'a later tick repeats no line')
    end)

    it('ticks nothing on a Prog other than 20', function()
        local w = makeWorld({ prog = 25 })
        local mark = w.mark()
        w.ticks(5)
        assert(#w.rec.ops == mark, 'a run under Prog 25 records nothing')
    end)

    -- Guards the start: three ticks of standing, then the file seated on its spawn rows with
    -- the hoplomachus last, on the man40620 mark.
    it('sets off three seconds after the entry lines', function()
        local w = makeWorld()
        w.ticks(timing.WALK_START_TICK - 1)
        for _, imperial in ipairs({ w.centurion, w.hoplomachus, w.sagittarius }) do
            assert(opCount(w.rec, isMoveOf(imperial.actorId)) == 0, 'the trio stands for the first three ticks')
        end

        local mark = w.mark()
        w.tick()
        for _, case in ipairs(
            {
                { actor = w.centurion,   distance = 9.5, label = 'the centurion' },
                { actor = w.sagittarius, distance = 7.0, label = 'the sagittarius' },
                { actor = w.hoplomachus, distance = 4.5, label = 'the hoplomachus' },
            }) do
            local moves = opsMatching(w.rec, isMoveOf(case.actor.actorId), mark)
            local x, y, z, rot = pointAt(w.T, case.distance)
            assert(#moves == 1 and approx(moves[1].x, x) and approx(moves[1].y, y) and approx(moves[1].z, z)
                and approx(moves[1].rot, rot) and moves[1].state == bahamut.actorState.ACTIVE,
                case.label .. ' steps to the trail point at ' .. case.distance .. ' with its y and facing')
        end

        for bnpcId, distance in pairs({ [CENTURION_BNPC_ID] = 5.0, [SAGITTARIUS_BNPC] = 2.5, [HOPLOMACHUS_BNPC] = 0.0 }) do
            local row = SPAWN_ROWS[bnpcId]
            local x, y, z = pointAt(w.T, distance)
            assert(approx(row.x, x) and approx(row.y, y) and approx(row.z, z),
                'spawn ' .. bnpcId .. ' stands on the trail at ' .. distance)
        end
    end)

    -- Guards the pace (retail record: "regardless of how closely the player follows").
    it('walks 4.5 yalms a tick whatever the player does', function()
        local w = makeWorld()
        local cursor = 5.0
        w.ticks(timing.WALK_START_TICK - 1)
        local function step(label)
            local mark = w.mark()
            w.tick()
            cursor = cursor + timing.TRAIL_STEP
            local moves = opsMatching(w.rec, isMoveOf(w.centurion.actorId), mark)
            local x, y, z, rot = pointAt(w.T, cursor)
            assert(#moves == 1 and approx(moves[1].x, x) and approx(moves[1].z, z) and approx(moves[1].y, y)
                and approx(moves[1].rot, rot), label .. ' moves the centurion to ' .. cursor)
        end

        for tick = 1, 12 do
            w.placeAlong(math.max(cursor - 5, 0))
            step('walking tick ' .. tick)
        end

        for tick = 1, 5 do
            w.placeAlong(math.max(cursor - 50, 0))
            step('a player 50 behind, tick ' .. tick)
        end

        for tick = 1, 5 do
            w.placeAlong(cursor + 30)
            step('a player 30 ahead, tick ' .. tick)
        end

        assert(opCount(w.rec, isMsgId(text.LEAVING)) == 0, 'a player on the route is never warned')
    end)

    -- Guards the release: enmity never decays, so a struck imperial is cleared each tick and
    -- the trail, not his handle, places him.
    it('releases a struck imperial and keeps him on his line', function()
        local w = makeWorld()
        w.ticks(timing.WALK_START_TICK)
        local cursor = 9.5
        w.placeAlong(cursor - 5)
        w.engineEngage(w.hoplomachus)
        w.hoplomachus.positionX = w.hoplomachus.positionX + 3
        local mark = w.mark()
        w.tick()
        cursor = cursor + timing.TRAIL_STEP
        assert(opCount(w.rec, isClearEnmityOf(w.hoplomachus.actorId), mark) == 1, 'the struck hoplomachus is released')
        assert(opCount(w.rec, isClearEnmityOf(w.centurion.actorId), mark) == 0, 'an unstruck imperial is left alone')
        local moves = opsMatching(w.rec, isMoveOf(w.hoplomachus.actorId), mark)
        local x, y, z = pointAt(w.T, cursor - 5.0)
        assert(#moves == 1 and approx(moves[1].x, x) and approx(moves[1].y, y) and approx(moves[1].z, z),
            'the struck hoplomachus keeps his line at the cursor less 5.0')
        assert(not w.hoplomachus:isEngaged(), 'the release leaves him unengaged')
    end)

    -- Guards the ring: unattackable once, on the centurion's commanded point, never his stale handle.
    it('keeps the ring on the centurion\'s commanded point, unattackable once', function()
        local w = makeWorld()
        local ring = w.ring.actorId
        local function ringMoveIn(mark)
            local moves = opsMatching(w.rec, isMoveOf(ring), mark)
            assert(#moves == 1, 'the ring moves once a tick, got ' .. #moves)
            assert(moves[1].rot == 0 and moves[1].state == bahamut.actorState.ACTIVE, 'the ring faces 0 and stays active')
            return moves[1]
        end

        for _ = 1, timing.WALK_START_TICK - 1 do
            local mark = w.mark()
            w.tick()
            local at = ringMoveIn(mark)
            local x, y, z = pointAt(w.T, 5.0)
            assert(approx(at.x, x) and approx(at.y, y) and approx(at.z, z), 'before the walk the ring stands on him')
        end

        local cursor = 5.0
        for step = 1, 4 do
            w.placeAlong(math.max(cursor - 5, 0))
            local before = { x = w.centurion.positionX, z = w.centurion.positionZ }
            local mark = w.mark()
            w.tick()
            cursor = cursor + timing.TRAIL_STEP
            local moved = opsMatching(w.rec, isMoveOf(w.centurion.actorId), mark)[1]
            local at = ringMoveIn(mark)
            assert(approx(at.x, moved.x) and approx(at.y, moved.y) and approx(at.z, moved.z),
                'walk tick ' .. step .. ' puts the ring on his commanded point')
            assert(not approx(at.x, before.x) or not approx(at.z, before.z),
                'walk tick ' .. step .. ' does not leave the ring on his stale handle')
        end

        local unattackable = opsMatching(w.rec, function(o) return o.tag == 'setattackable' end)
        assert(#unattackable == 1 and unattackable[1].actorId == ring and unattackable[1].value == false,
            'the ring is made unattackable exactly once')
    end)

    -- Guards the leash: 60 yalms from the trail still ahead, one warning, ten ticks to the eject.
    it('warns once beyond 60 yalms of the trail ahead and ejects after ten ticks', function()
        local w = makeWorld()
        local sx, _, sz = pointAt(w.T, 5.0)
        local away = { x = sx - 70, z = sz }
        local _, offset = bahamut.trail.project(w.T, away.x, away.z, 5.0, w.T.length)
        assert(approx(offset, 70, 0.01), 'the away point is 70 yalms from every remaining trail point, got ' .. offset)
        local isWarning = isAreaMsg(text.LEAVING)

        w.place(away.x, away.z, nil, 0.75)
        w.tick()
        assert(opCount(w.rec, isWarning) == 1, 'the first tick away warns once')
        local warning = opsMatching(w.rec, isWarning)[1]
        assert(warning.owner == WORLD_MASTER_ID and warning.logType == SYSTEM and warning.params.n == 0,
            'the warning is a bare system line')
        w.ticks(timing.LEASH_TICKS - 2)
        assert(opCount(w.rec, isWarning) == 1, 'ticks 2-9 away warn no more')
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'nine ticks away keep the duty')
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, 'eject', 'the leash')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'an ejected run ticks nothing')
    end)

    -- Guards the leash anchor: the trail ahead of the file, not the centurion.
    it('never ejects a player who runs ahead on the route', function()
        local w = makeWorld()
        w.placeAlong(150)
        local cx, _, cz = pointAt(w.T, 5.0 + timing.TRAIL_STEP * 12)
        assert(horizontal(cx, cz, w.player.positionX, w.player.positionZ) > 60,
            'the player stands more than 60 yalms from the file')
        w.ticks(15)
        assert(opCount(w.rec, isMsgId(text.LEAVING)) == 0 and opCount(w.rec, isTag('contentFinished')) == 0,
            'fifteen ticks ahead of the file warn and fail nothing')
    end)

    -- Guards the ambush: raised only at the trail end, every five seconds until MAN40625 has
    -- played, with the leash off while it plays.
    it('raises the ambush at the trail end until MAN40625 has played', function()
        local w = makeWorld()
        local endTick = w.toTrailEnd()
        assert(opCount(w.rec, isSignal(AMBUSH_SIGNAL)) == 0, 'no raise before the trail ends')
        local finish = trailEnd(w)
        local mark = w.mark()
        w.place(finish.x + 200, finish.z)
        w.tick()
        assert(opCount(w.rec, isSignal(AMBUSH_SIGNAL), mark) == 1, 'the tick after the end raises the ambush')
        for _, imperial in ipairs({ w.centurion, w.hoplomachus, w.sagittarius }) do
            assert(opCount(w.rec, isMoveOf(imperial.actorId), mark) == 0, 'the trio stands during the ambush')
        end

        w.tickTo(endTick + 1 + timing.SIGNAL_RESEND_S - 1)
        assert(opCount(w.rec, isSignal(AMBUSH_SIGNAL)) == 1, 'no repeat inside 5 s')
        w.tick()
        assert(opCount(w.rec, isSignal(AMBUSH_SIGNAL)) == 2, 'a repeat 5 s on')
        w.tickTo(endTick + 1 + 2 * timing.SIGNAL_RESEND_S)
        assert(opCount(w.rec, isSignal(AMBUSH_SIGNAL)) == 3, 'and again 5 s after that')
        assert(opCount(w.rec, isMsgId(text.LEAVING)) == 0 and opCount(w.rec, isTag('contentFinished')) == 0,
            'a player 200 away during the ambush is not leashed')

        w.place(finish.x, finish.z, finish.y)
        mark = w.openFight()
        assert(opCount(w.rec, isPlayerMsg(text.DEFEAT_GROUP), mark) == 1, 'the flag opens the fight')
        assert(opCount(w.rec, isSignal(AMBUSH_SIGNAL), mark) == 0, 'the fight tick raises nothing')
        mark = w.mark()
        w.ticks(12)
        assert(opCount(w.rec, isSignal(AMBUSH_SIGNAL), mark) == 0, 'the raise stops once MAN40625 has played')
    end)

    -- Guards the fight: full HP and MP, the escorts unlocked, the trio on the player and the
    -- juggernaut held in place, with the fight objective.
    it('opens the fight on the ambush flag', function()
        local w = makeWorld()
        w.toTrailEnd()
        local mark = w.openFight()
        local rec = w.rec
        assert(opCount(rec, function(o) return o.tag == 'sethp' and o.actorId == HOOK_ID and o.val == PLAYER_MAX_HP end, mark) == 1,
            'the player is healed to full HP')
        assert(opCount(rec, function(o) return o.tag == 'setmp' and o.actorId == HOOK_ID and o.val == PLAYER_MAX_MP end, mark) == 1,
            'the player is restored to full MP')
        assert(opCount(rec, isSetModOf(w.hoplomachus.actorId, MINIMUM_HP_LOCK, 0), mark) == 1
            and opCount(rec, isSetModOf(w.sagittarius.actorId, MINIMUM_HP_LOCK, 0), mark) == 1,
            'both escorts lose the HP lock')
        assert(opCount(rec, function(o) return o.tag == 'setmod' and o.actorId == w.centurion.actorId end, mark) == 0,
            'the centurion keeps his lock')
        for _, imperial in ipairs({ w.centurion, w.hoplomachus, w.sagittarius }) do
            assert(opCount(rec, isEngageOf(imperial.actorId, PLAYER_ID), mark) == 1,
                'imperial ' .. imperial.actorId .. ' engages the player')
        end

        local spawned = opsMatching(rec, isTag('spawnBnpc'), mark)
        assert(#spawned == 1 and spawned[1].bnpcId == JUGGERNAUT_BNPC_ID, 'the fight spawns the juggernaut once')
        local juggernautId = contentNpcActorId(SPAWN_ROWS[JUGGERNAUT_BNPC_ID].member)
        assert(opCount(rec, function(o)
            return o.tag == 'changestate' and o.actorId == juggernautId and o.state == bahamut.actorState.ACTIVE
        end, mark) == 1, 'the juggernaut renders hostile')
        assert(opCount(rec, isSetModOf(juggernautId, MINIMUM_HP_LOCK, 1), mark) == 1
            and opCount(rec, isSetModOf(juggernautId, MOVEMENT_SPEED, 0), mark) == 1,
            'the juggernaut is locked and never chases')
        assert(rawequal(rec.directorAdds[#rec.directorAdds], rec.spawnHandles[JUGGERNAUT_BNPC_ID]),
            'the juggernaut joins the content director')
        local logs = opsMatching(rec, isPlayerMsg(text.DEFEAT_GROUP), mark)
        local banners = opsMatching(rec, isAttention(text.DEFEAT_GROUP), mark)
        assert(#logs == 1 and logs[1].params[1] == CENTURION_NAME and logs[1].params[2] == 3
            and #banners == 1 and banners[1].params[1] == CENTURION_NAME and banners[1].params[2] == 3,
            'the fight objective is a log line and a banner with (3207001, 3)')
    end)

    -- Guards the juggernaut: its swing is held before the engage, on its first roster tick, and
    -- the cannon hint follows five seconds into the fight.
    it('holds the juggernaut\'s swing, engages it on its first roster tick and hints at the cannon five seconds in', function()
        local w = makeWorld()
        w.toTrailEnd()
        local fightMark = w.openFight()
        local juggernautId = w.juggernaut().actorId
        assert(opCount(w.rec, function(o) return o.actorId == juggernautId and o.tag == 'setmobmod' end, fightMark) == 0
            and opCount(w.rec, function(o) return o.actor == juggernautId end, fightMark) == 0,
            'the spawn tick neither holds nor engages the juggernaut')
        local mark = w.mark()
        w.tick()
        local iHold = opIndex(w.rec, function(o)
            return o.tag == 'setmobmod' and o.actorId == juggernautId and o.mod == bahamut.mobModifier.NO_AUTO_ATTACK
                and o.val == 1
        end, mark)
        local iEngage = opIndex(w.rec, isEngageOf(juggernautId, PLAYER_ID), mark)
        assert(iHold and iEngage and iHold < iEngage, 'its first roster tick holds the swing, then engages')
        mark = w.mark()
        w.ticks(20)
        assert(opCount(w.rec, function(o) return o.tag == 'setmobmod' or o.actor == juggernautId end, mark) == 0,
            'the hold and the engage run once')

        local hints = opsMatching(w.rec, isPlayerMsg(text.CANNON_HINT))
        assert(#hints == 1 and hints[1].params[1] == JUGGERNAUT_NAME and hints[1].params[2] == 1
            and hints[1].params[3] == MAGITEK_CANNON,
            'the hint is one log line with (3202401, 1, 23224)')
        assert(opCount(w.rec, isAttention(text.CANNON_HINT)) == 1, 'and one banner')
        local probe = makeWorld()
        probe.toTrailEnd()
        probe.openFight()
        probe.tickTo(probe.fightAt + timing.CANNON_HINT_S - 1)
        assert(opCount(probe.rec, isPlayerMsg(text.CANNON_HINT)) == 0, 'no hint before five seconds')
        probe.tick()
        assert(opCount(probe.rec, isPlayerMsg(text.CANNON_HINT)) == 1, 'the hint at five seconds')
    end)

    -- Guards the cannon: the blast point is frozen on the player as the ring appears, 27 s into
    -- the fight and every 50 s, and the marker clears at the impact.
    it('aims each cannon at the player\'s spot 27 s into the fight and every 50 s', function()
        local w = fightWorld()
        local juggernautId = w.juggernaut().actorId
        local finish = trailEnd(w)
        for index, windup in ipairs({ timing.CANNON_WINDUP_S, timing.CANNON_WINDUP_S + timing.CANNON_CADENCE_S, timing.CANNON_WINDUP_S + 2 * timing.CANNON_CADENCE_S }) do
            local label = 'windup ' .. index
            w.place(finish.x + index, finish.z - index, finish.y + 0.25)
            w.tickTo(w.fightAt + windup - 1)
            assert(opCount(w.rec, isTag('useskillat')) == index - 1, label .. ' waits for fight + ' .. windup)
            local spot = { x = w.player.positionX, y = w.player.positionY, z = w.player.positionZ }
            local mark = w.mark()
            w.tick()
            local markers = opsMatching(w.rec, isTag('spawnActor'), mark)
            assert(#markers == 1 and markers[1].classId == MARKER_CLASS_ID and markers[1].uniqueId == 'Man406_Cannon_Warning'
                and approx(markers[1].x, spot.x) and approx(markers[1].y, spot.y) and approx(markers[1].z, spot.z)
                and markers[1].rot == 0 and markers[1].motionPack == 0,
                label .. ' draws the warning ring on the player\'s spot')
            assert(markers[1].actorId == contentSpawnActorId(1), label .. ' takes spawn ordinal 1')
            local shots = opsMatching(w.rec, isTag('useskillat'), mark)
            assert(#shots == 1 and shots[1].actorId == juggernautId and shots[1].skill == MAGITEK_CANNON
                and approx(shots[1].x, spot.x) and approx(shots[1].y, spot.y) and approx(shots[1].z, spot.z)
                and shots[1].windup == 8000,
                label .. ' queues Magitek Cannon on the frozen spot with an 8000 ms windup')
            w.place(finish.x - 10, finish.z + 10, finish.y)
            w.tickTo(w.fightAt + windup + 7)
            assert(opCount(w.rec, isTag('despawn'), mark) == 0, label .. ' keeps the ring through the windup')
            mark = w.mark()
            w.tick()
            local cleared = opsMatching(w.rec, isTag('despawn'), mark)
            assert(#cleared == 1 and cleared[1].actorId == markers[1].actorId, label .. ' clears the ring at the impact')
        end

        assert(bahamut.action.MAGITEK_CANNON == MAGITEK_CANNON and bahamut.enpcClass.CANNON_WARNING_MARKER == MARKER_CLASS_ID,
            'the cannon is command 23224 and the ring class 1080056')
    end)

    it('holds a windup until the juggernaut is on the roster', function()
        local w = fightWorld()
        w.tickTo(w.fightAt + 2)
        local juggernaut = w.juggernaut()
        w.kill(juggernaut)
        w.tickTo(w.fightAt + timing.CANNON_WINDUP_S)
        assert(opCount(w.rec, isTag('spawnActor')) == 0 and opCount(w.rec, isTag('useskillat')) == 0,
            'an absent juggernaut draws no ring and fires nothing')
        w.revive(juggernaut)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isTag('spawnActor'), mark) == 1 and opCount(w.rec, isTag('useskillat'), mark) == 1,
            'the windup runs on the juggernaut\'s next roster tick')
    end)

    -- Guards the flight: both escorts dead is the only gate, opened at the next impact and at
    -- most 45 s after the second death.
    it('opens the flight at the next impact after both escorts fall, at most 45 s later', function()
        for _, case in ipairs(
            {
                { drop = 20, flee = 35 },
                { drop = 35, flee = 80 },
                { drop = 50, flee = 85 },
            }) do
            local label = 'escorts down at fight + ' .. case.drop
            local w = fightWorld()
            w.tickTo(w.fightAt + case.drop - 1)
            w.kill(w.hoplomachus)
            w.kill(w.sagittarius)
            w.tickTo(w.fightAt + case.flee - 1)
            assert(opCount(w.rec, isPlayerMsg(text.FLEE)) == 0, label .. ' waits for fight + ' .. case.flee)
            local mark = w.mark()
            w.tick()
            local lines = opsMatching(w.rec, isPlayerMsg(text.FLEE), mark)
            local banners = opsMatching(w.rec, isAttention(text.FLEE), mark)
            assert(#lines == 1 and lines[1].params[1] == CENTURION_NAME and lines[1].params[2] == 1
                and #banners == 1 and banners[1].params[1] == CENTURION_NAME and banners[1].params[2] == 1,
                label .. ' opens the flight at fight + ' .. case.flee .. ' with 50048 as a log line and a banner')
            assert(opCount(w.rec, isClearEnmityOf(w.centurion.actorId), mark) == 1, label .. ' releases the centurion')
        end
    end)

    it('never flees while an escort stands', function()
        local w = fightWorld()
        w.tickTo(w.fightAt + 10)
        w.kill(w.hoplomachus)
        w.ticks(200)
        assert(opCount(w.rec, isMsgId(text.FLEE)) == 0, 'one escort standing keeps the centurion')
    end)

    -- Guards the withdrawal: from where he stands, four yalms a tick, released when struck,
    -- and the ring on his commanded point.
    it('runs the centurion from where he stands along the withdrawal at 4 yalms a tick', function()
        local w = fightWorld()
        local fleeAt = reachFlee(w, 45)
        local first = bahamut.dutyTrails.futuresPerfectFlee[1]
        local live = { x = w.centurion.positionX, y = w.centurion.positionY, z = w.centurion.positionZ }
        assert(not approx(live.x, first.x), 'he fought away from the withdrawal\'s first corner')
        local corners = { live }
        for _, corner in ipairs(bahamut.dutyTrails.futuresPerfectFlee) do
            corners[#corners + 1] = corner
        end

        local expected = bahamut.trail.new(corners)
        assert(opCount(w.rec, isMsgId(text.FLEE)) == 1, 'the flight opened at fight + 35')
        assert(w.elapsed == fleeAt, 'the flight tick is fight + 35')
        local previous
        for step = 1, 6 do
            if step == 3 then
                w.engineEngage(w.centurion)
            end

            local mark = w.mark()
            w.tick()
            local moves = opsMatching(w.rec, isMoveOf(w.centurion.actorId), mark)
            local x, y, z, rot = pointAt(expected, timing.FLEE_STEP * step)
            assert(#moves == 1 and approx(moves[1].x, x) and approx(moves[1].y, y) and approx(moves[1].z, z)
                and approx(moves[1].rot, rot) and moves[1].state == bahamut.actorState.ACTIVE,
                'flight tick ' .. step .. ' runs him to ' .. timing.FLEE_STEP * step .. ' along the withdrawal from his own point')
            if previous ~= nil then
                assert(approx(horizontal(previous.x, previous.z, moves[1].x, moves[1].z), timing.FLEE_STEP),
                    'flight tick ' .. step .. ' steps 4.0 horizontal yalms')
            end

            local rings = opsMatching(w.rec, isMoveOf(w.ring.actorId), mark)
            assert(#rings == 1 and approx(rings[1].x, x) and approx(rings[1].z, z), 'the ring follows him')
            assert(opCount(w.rec, isClearEnmityOf(w.centurion.actorId), mark) == (step == 3 and 1 or 0),
                'flight tick ' .. step .. ' releases him only when struck')
            previous = moves[1]
        end
    end)

    -- Guards the win: at the withdrawal's end with the player inside 60 yalms every hostile stands
    -- down, the player is released once, and the cannon stops.
    it('wins at the withdrawal end with the player inside 60 yalms, then stands everyone down', function()
        local w = fightWorld()
        local fleeAt = reachFlee(w, 45)
        local winAt = fleeAt + 45
        local juggernaut = w.juggernaut()
        w.tickTo(winAt - 1)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0, 'no win before the withdrawal ends')
        local markerId = opsMatching(w.rec, isTag('spawnActor'))[2].actorId
        assert(opCount(w.rec, function(o) return o.tag == 'despawn' end) == 1,
            'the second ring is live when the win lands')
        local finish = fleeEnd(w)
        w.place(finish.x + 30, finish.z, finish.y)
        w.player.target = juggernaut.actorId
        w.engineEngage(juggernaut)
        w.engineEngage(w.centurion)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isSignal(WIN_SIGNAL), mark) == 1, 'the win raises at once')
        assert(opCount(w.rec, isClearEnmityOf(juggernaut.actorId), mark) == 1
            and opCount(w.rec, isClearEnmityOf(w.centurion.actorId), mark) >= 1,
            'every engaged hostile stands down')
        assert(opCount(w.rec, isTag('disengage'), mark) == 1, 'the player is released')
        local cleared = opsMatching(w.rec, isTag('despawn'), mark)
        assert(#cleared == 1 and cleared[1].actorId == markerId, 'the live ring is cleared')
        local iSignal = opIndex(w.rec, isSignal(WIN_SIGNAL), mark)
        local iClear = opIndex(w.rec, isClearEnmityOf(juggernaut.actorId), mark)
        assert(iClear < iSignal, 'the hostiles stand down before the raise')

        mark = w.mark()
        w.ticks(timing.SIGNAL_RESEND_S * 2)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL), mark) == 2, 'the win resends every five seconds')
        assert(opCount(w.rec, isTag('disengage'), mark) == 0, 'the player is released once')
        w.tickTo(w.fightAt + timing.CANNON_WINDUP_S + 2 * timing.CANNON_CADENCE_S + 1)
        assert(opCount(w.rec, isTag('useskillat'), mark) == 0 and opCount(w.rec, isTag('spawnActor'), mark) == 0,
            'no cannon fires after the win')
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'the waiter, not the tick, ends the duty')
    end)

    it('holds the win while the player is beyond 60 yalms of the end', function()
        local w = fightWorld()
        local fleeAt = reachFlee(w, 40)
        local finish = fleeEnd(w)
        w.tickTo(fleeAt + 40 - 1)
        w.place(finish.x + 80, finish.z, finish.y)
        local mark = w.mark()
        w.ticks(3)
        assert(opCount(w.rec, isAreaMsg(text.LEAVING), mark) == 1, 'a player 80 from the end is warned')
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0, 'and the win waits')
        w.place(finish.x + 30, finish.z, finish.y)
        mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isSignal(WIN_SIGNAL), mark) == 1, 'a player back within 60 wins')
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'the leash never ran out')
    end)

    it('reminds at 20, 10 and 5 minutes and 30 seconds left, and fails at the wall', function()
        local w = fightWorld()
        local function reminders(id, value)
            return opCount(w.rec, isTimeLeft(id, value))
        end
        local schedule =
        {
            { second = 600,                      id = text.TIME,    value = 20 },
            { second = 1200,                     id = text.TIME,    value = 10 },
            { second = 1500,                     id = text.TIME,    value = 5 },
            { second = timing.DUTY_LIMIT_S - 30, id = text.SECONDS, value = 30 },
        }
        for _, step in ipairs(schedule) do
            w.tickTo(step.second - 1)
            assert(reminders(step.id, step.value) == 0, step.id .. ' (' .. step.value .. ') waits for '
                .. step.second .. ' s')
            w.tick()
            assert(reminders(step.id, step.value) == 1, step.id .. ' (' .. step.value .. ') fires at '
                .. step.second .. ' s')
        end

        w.tickTo(timing.DUTY_LIMIT_S - 1)
        for _, step in ipairs(schedule) do
            assert(reminders(step.id, step.value) == 1, step.id .. ' (' .. step.value .. ') fires once')
            local line = opsMatching(w.rec, isTimeLeft(step.id, step.value))[1]
            assert(line.owner == WORLD_MASTER_ID and line.logType == SYSTEM and line.params.n == 1,
                step.id .. ' is a log line only')
        end

        assert(opCount(w.rec, isAttention(text.TIME)) == 1, 'only the entry clock is a banner')
        assert(opCount(w.rec, isTag('contentFinished')) == 0, 'the duty runs to its wall')
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, 'eject', 'the timeout')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'the fail runs once')
    end)

    -- Guards the wall: a finish during MAN40625 or the pE30 chain would drop the parked scene.
    it('never fails at the wall during MAN40625 or the pE30 chain', function()
        local won = fightWorld({ onlineAt = 1625 })
        local fleeAt = reachFlee(won, 40)
        assert(fleeAt + 40 == 1795, 'the planned run wins at 1795 s, got ' .. (fleeAt + 40))
        won.tickTo(1795)
        assert(opCount(won.rec, isSignal(WIN_SIGNAL)) == 1, 'the run is won at 1795 s')
        won.tickTo(1810)
        assert(opCount(won.rec, isSignal(WIN_SIGNAL)) == 4, 'the win keeps resending past the wall')
        assert(opCount(won.rec, isTag('contentFinished')) == 0 and opCount(won.rec, isTag('warpPublic')) == 0,
            'a won run never fails at the wall')

        local ambush = makeWorld()
        ambush.offline()
        ambush.tickTo(1700)
        local endTick = ambush.toTrailEnd()
        assert(endTick == 1795, 'the planned walk ends at 1795 s, got ' .. endTick)
        local finish = trailEnd(ambush)
        ambush.place(finish.x, finish.z, finish.y)
        ambush.tickTo(1805)
        assert(opCount(ambush.rec, isSignal(AMBUSH_SIGNAL)) == 2, 'the ambush keeps resending past the wall')
        assert(opCount(ambush.rec, isTag('contentFinished')) == 0, 'a run in MAN40625 never fails at the wall')
        local mark = ambush.openFight()
        assert(opCount(ambush.rec, isPlayerMsg(text.DEFEAT_GROUP), mark) == 1
            and opCount(ambush.rec, isTag('contentFinished'), mark) == 0,
            'the flag opens the fight at 1806 s')
        mark = ambush.mark()
        ambush.tick()
        assertFail(ambush, mark, 'eject', 'the first fight tick past the wall')
    end)

    -- Guards the reminders against the suspended wall: none counts down during MAN40625 or the pE30 chain.
    it('holds the reminders while the wall waits', function()
        local won = fightWorld({ onlineAt = 1325 })
        local fleeAt = reachFlee(won, 40)
        assert(fleeAt + 40 == 1495, 'the planned run wins at 1495 s, got ' .. (fleeAt + 40))
        won.tickTo(1495)
        assert(opCount(won.rec, isSignal(WIN_SIGNAL)) == 1, 'the run is won at 1495 s')
        assert(opCount(won.rec, isTimeLeft(text.TIME, 20)) == 1 and opCount(won.rec, isTimeLeft(text.TIME, 10)) == 1,
            'the reminders due before the win print')
        won.tickTo(timing.DUTY_LIMIT_S + 10)
        assert(opCount(won.rec, isTimeLeft(text.TIME, 5)) == 0, 'no five-minute line after the win')
        assert(opCount(won.rec, isTimeLeft(text.SECONDS, 30)) == 0, 'no thirty-second line after the win')
        assert(opCount(won.rec, isTag('contentFinished')) == 0, 'a won run never fails at the wall')

        local ambush = makeWorld()
        ambush.offline()
        ambush.tickTo(1400)
        local endTick = ambush.toTrailEnd()
        assert(endTick == 1495, 'the planned walk ends at 1495 s, got ' .. endTick)
        local finish = trailEnd(ambush)
        ambush.place(finish.x, finish.z, finish.y)
        ambush.tickTo(1510)
        assert(opCount(ambush.rec, isSignal(AMBUSH_SIGNAL)) == 3, 'MAN40625 is still raised at 1510 s')
        assert(opCount(ambush.rec, isTimeLeft(text.TIME, 5)) == 0, 'no five-minute line during MAN40625')
        ambush.openFight()
        local mark = ambush.mark()
        ambush.tick()
        assert(opCount(ambush.rec, isTimeLeft(text.TIME, 5), mark) == 1, 'the first fight tick prints the five-minute line')
        ambush.ticks(5)
        assert(opCount(ambush.rec, isTimeLeft(text.TIME, 5)) == 1, 'the five-minute line prints once')
    end)

    -- Guards the knockout (Do1YA267ZOk 14:36): the three retail lines, the unbind, the finish,
    -- no eject, and a live ring cleared last.
    it('fails a knockout with the retail lines and no eject', function()
        local w = fightWorld()
        w.tickTo(w.fightAt + timing.CANNON_WINDUP_S)
        local markerId = opsMatching(w.rec, isTag('spawnActor'))[1].actorId
        w.dead = true
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, 'ko', 'the knockout')
        local ko = opsMatching(w.rec, isAreaMsg(text.KO), mark)[1]
        assert(ko.owner == WORLD_MASTER_ID and ko.logType == SYSTEM and ko.params.n == 3
            and rawequal(ko.params[1], w.hookPlayer) and ko.params[2] == 0 and rawequal(ko.params[3], w.hookPlayer),
            'row 25020 carries (player, 0, player)')
        assert(text.KO == 25020, 'the knockout line is row 25020')
        assert(opCount(w.rec, isMsgId(text.LEFT), mark) == 0, 'a knockout prints no 34110')
        local last = w.rec.ops[#w.rec.ops]
        assert(last.tag == 'despawn' and last.actorId == markerId, 'the live ring is cleared last')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'a failed run ticks nothing')
    end)

    -- Guards the camp-marker eject: an ejection inside the camp trigger's circle would raise the ask.
    it('ejects onto the camp marker inside the camp trigger\'s reach', function()
        local w = makeWorld()
        w.place(FIELD_LANDING.x + 5, FIELD_LANDING.z, FIELD_LANDING.y, 0.5)
        local guard = 0
        while opCount(w.rec, isTag('contentFinished')) == 0 and guard < 200 do
            w.tick()
            guard = guard + 1
        end

        local from = opIndex(w.rec, isAreaMsg(text.UNBOUND)) - 1
        assertFail(w, from, 'eject', 'the leash at the camp',
            { x = CAMP_MARKER.x, y = CAMP_MARKER.y, z = CAMP_MARKER.z, rot = 0.5 })
    end)

    it('runs the finisher once on a GM abort', function()
        local w = makeWorld()
        w.placeAlong(30)
        w.ticks(2)
        assert(horizontal(w.player.positionX, w.player.positionZ, FIELD_LANDING.x, FIELD_LANDING.z) > 8,
            'the player stands outside the camp trigger\'s reach')
        local mark = w.mark()
        w.abort()
        assertFail(w, mark, 'eject', 'the abort')
        mark = w.mark()
        w.abort()
        assert(#w.rec.ops == mark, 'a second abort records nothing')
        w.ticks(3)
        assert(#w.rec.ops == mark, 'an aborted run ticks nothing')
    end)

    -- Guards the route literals: the navmesh trail from the man40620 imperial mark to marker
    -- 11001906 and the withdrawal to the sibling-calibrated end.
    it('walks the 414.54-yalm trail to marker 11001906 and a 122.58-yalm withdrawal', function()
        local w = makeWorld()
        local trail = bahamut.dutyTrails.futuresPerfectField
        assert(#trail == 16, 'the trail has 16 corners, got ' .. #trail)
        assert(approx(w.T.length, 414.538), 'the trail is 414.538 horizontal yalms, got ' .. w.T.length)
        assert(approx(trail[1].x, -213.322) and approx(trail[1].y, 19.143) and approx(trail[1].z, -689.771),
            'the trail starts on the man40620 imperial mark')
        local last = trail[#trail]
        assert(approx(last.x, 173.430) and approx(last.z, -641.260), 'the trail ends on marker 11001906')
        local corners = bahamut.dutyTrails.futuresPerfectFlee
        local flee = bahamut.trail.new(corners)
        assert(#corners == 11, 'the withdrawal has 11 corners, got ' .. #corners)
        assert(approx(flee.length, 122.577), 'the withdrawal is 122.577 horizontal yalms, got ' .. flee.length)
    end)

    -- Guards the owner-left guard: a copy its owner left by Return or teleport ends on its next
    -- tick, silently and before the knockout, the leash or the wall.
    it('ends a field its owner left, silently and before anything else', function()
        local function assertSilentEnd(w, label)
            local mark = w.mark()
            w.tick()
            local ops = {}
            for index = mark + 1, #w.rec.ops do
                ops[#ops + 1] = w.rec.ops[index].tag
            end

            assert(#ops == 1 and ops[1] == 'contentFinished',
                label .. ' records exactly contentFinished, got {' .. table.concat(ops, ',') .. '}')
            mark = w.mark()
            w.tick()
            assert(#w.rec.ops == mark, label .. ' calls nothing once finished')
        end

        local track = makeWorld()
        track.ticks(timing.WALK_START_TICK + 2)
        track.leave(nil)
        assertSilentEnd(track, 'a walk left')

        local ambush = makeWorld()
        ambush.toTrailEnd()
        ambush.tick()
        ambush.leave(nil)
        assertSilentEnd(ambush, 'an ambush left')

        local fight = fightWorld()
        fight.tickTo(fight.fightAt + timing.CANNON_WINDUP_S)
        assert(opCount(fight.rec, isTag('spawnActor')) == 1 and opCount(fight.rec, isTag('despawn')) == 0,
            'the fight case leaves with a ring live')
        fight.leave(nil)
        assertSilentEnd(fight, 'a fight left with a live ring')

        local flee = fightWorld()
        local fleeAt = reachFlee(flee, 40)
        flee.tickTo(fleeAt + 3)
        flee.leave(nil)
        assertSilentEnd(flee, 'a flight left')

        local won = fightWorld()
        local wonFleeAt = reachFlee(won, 40)
        won.tickTo(wonFleeAt + 40 + 2)
        assert(opCount(won.rec, isSignal(WIN_SIGNAL)) == 1, 'the won case leaves after the win')
        won.leave(nil)
        assertSilentEnd(won, 'a won run left')

        local dead = makeWorld()
        dead.ticks(2)
        dead.dead = true
        dead.leave(nil)
        assertSilentEnd(dead, 'a knocked-out owner who left')

        local relaunched = makeWorld()
        relaunched.ticks(2)
        relaunched.leave('SimpleContentMan40603')
        assertSilentEnd(relaunched, 'an owner now in the cave')
    end)
end)

describe('SimpleContentMan40604 aftermath onUpdate contract', function()
    local LANDING = { x = -205.201, y = 18.645, z = -680.202, rot = 2.266 }
    local COMPANION_POST = { x = -203.326, y = 18.686, z = -682.426, rot = 0.238 }

    local function camp()
        return makeWorld(
            {
                contentPath = 'scripts/instances/quests/Mor_Dhona/Futures_Perfect_Camp.lua',
                contentName = 'SimpleContentMan40604',
                landing = LANDING,
                prog = 30,
            })
    end

    it('spawns the companion at the wake mark and binds once', function()
        local w = camp()
        local rec = w.rec
        assert(#rec.spawnedActors == 1, 'the aftermath spawns one actor')
        local companion = rec.spawnedActors[1]
        assert(companion.classId == COMPANION_CLASS_ID and companion.uniqueId == 'Path_Companion'
            and approx(companion.x, COMPANION_POST.x) and approx(companion.y, COMPANION_POST.y)
            and approx(companion.z, COMPANION_POST.z) and approx(companion.rot, COMPANION_POST.rot)
            and companion.motionPack == 0 and companion.displayName == COMPANION_NICKNAME,
            'the companion stands on the wake mark under the player\'s nickname')
        assert(#rec.directorAdds == 3 and rawequal(rec.directorAdds[1], w.hookPlayer)
            and rawequal(rec.directorAdds[2], w.director) and rec.directorAdds[3].actorId == companion.actorId,
            'the director rosters the player, itself and the companion')
        assert(rec.ops[#rec.ops].tag == 'startContentGroup', 'the content group starts last')
        w.tick()
        local lines = opsMatching(rec, isTag('msg'))
        assert(#lines == 1 and lines[1].via == 'area' and lines[1].id == text.BOUND and lines[1].params.n == 0,
            'the first live tick binds')
        w.ticks(5)
        assert(opCount(rec, isTag('msg')) == 1, 'later ticks say nothing')
    end)

    -- Guards the walk-out (Do1YA267ZOk 29:14-29:30): a warning at 35 yalms, the leave lines at 40.
    it('warns at 35 yalms and leaves at 40 with 34110 then 50012', function()
        local w = camp()
        local isWarning = isAreaMsg(text.LEAVING)
        w.tick()
        w.place(LANDING.x + 36, LANDING.z)
        w.tick()
        assert(opCount(w.rec, isWarning) == 1, 'a player 36 out is warned')
        w.ticks(2)
        assert(opCount(w.rec, isWarning) == 1, 'once')
        w.place(LANDING.x + 20, LANDING.z)
        w.tick()
        w.place(LANDING.x + 36, LANDING.z)
        w.tick()
        assert(opCount(w.rec, isWarning) == 2, 'a return re-arms the warning')
        w.place(LANDING.x + 41, LANDING.z, LANDING.y, 1.25)
        local mark = w.mark()
        w.tick()
        local iLeft = opIndex(w.rec, isAreaMsg(text.LEFT), mark)
        local iUnbound = opIndex(w.rec, isAreaMsg(text.UNBOUND), mark)
        local iFinished = opIndex(w.rec, isTag('contentFinished'), mark)
        local iWarp = opIndex(w.rec, isTag('warpPublic'), mark)
        assert(iLeft and iUnbound and iFinished and iWarp and iLeft < iUnbound and iUnbound < iFinished
            and iFinished < iWarp, 'a player 41 out leaves with 34110, 50012, the finish and the warp')
        local warp = w.rec.ops[iWarp]
        assert(warp.actorId == HOOK_ID and approx(warp.x, LANDING.x + 41) and approx(warp.z, LANDING.z)
            and approx(warp.rot, 1.25), 'the walk-out lands where the player stands')
        assert(opCount(w.rec, isMsgId(text.KO)) == 0 and opCount(w.rec, isMsgId(text.FAILED)) == 0,
            'the walk-out prints no failure line')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'a finished aftermath ticks nothing')
    end)

    -- Guards the teleport out: one zone change, no leave lines.
    it('ends silently when a teleport took the owner out', function()
        local w = camp()
        w.tick()
        w.place(LANDING.x + 900, LANDING.z)
        w.leave(nil)
        local mark = w.mark()
        w.tick()
        assert(#w.rec.ops == mark + 1 and w.rec.ops[mark + 1].tag == 'contentFinished',
            'the teleported owner\'s aftermath ends once and does nothing else')
        assert(opCount(w.rec, isMsgId(text.LEAVING)) == 0 and opCount(w.rec, isMsgId(text.LEFT)) == 0
            and opCount(w.rec, isMsgId(text.UNBOUND)) == 0 and opCount(w.rec, isTag('warpPublic')) == 0,
            'no leave line and no second warp')
    end)
end)

describe('Futures Perfect Hall and cave owner-left guard', function()
    for _, case in ipairs(
        {
            {
                label = 'the Hall',
                contentPath = 'scripts/instances/quests/Merchants_Ward/Futures_Perfect.lua',
                contentName = 'SimpleContentMan40601',
                landing = { x = -126.200, y = 1.200, z = -160.000, rot = 1.600 },
                prog = 5,
                lines = 1,
            },
            {
                label = 'the cave',
                contentPath = 'scripts/instances/quests/Mor_Dhona/Futures_Perfect_Echo.lua',
                contentName = 'SimpleContentMan40603',
                landing = { x = 265.470, y = 56.408, z = -799.867, rot = -1.654 },
                prog = 25,
                lines = 0,
            },
        }) do
        it('ends ' .. case.label .. ' when its owner left, and only then', function()
            local w = makeWorld(case)
            w.ticks(10)
            assert(opCount(w.rec, isTag('contentFinished')) == 0, case.label .. ' runs while its owner is inside')
            assert(opCount(w.rec, isTag('msg')) == case.lines, case.label .. ' sends ' .. case.lines .. ' line(s)')
            if case.lines == 1 then
                assert(opCount(w.rec, isAreaMsg(text.BOUND)) == 1, case.label .. ' binds once')
            end

            w.leave(nil)
            local mark = w.mark()
            w.tick()
            assert(#w.rec.ops == mark + 1 and w.rec.ops[mark + 1].tag == 'contentFinished',
                case.label .. ' ends once its owner left, and says nothing')
            mark = w.mark()
            w.ticks(2)
            assert(#w.rec.ops == mark, case.label .. ' ticks nothing once finished')
        end)
    end
end)

describe('Futures Perfect cave roster', function()
    local CAVE =
    {
        contentPath = 'scripts/instances/quests/Mor_Dhona/Futures_Perfect_Echo.lua',
        contentName = 'SimpleContentMan40603',
        landing = { x = 265.470, y = 56.408, z = -799.867, rot = -1.654 },
        prog = 25,
    }

    it('seats each child in its own man40645 idle pose', function()
        local w = makeWorld(CAVE)
        local expected =
        {
            Man406_Shuddering_Child = 1035,
            Man406_Cowering_Child = 1077,
            Man406_Shivering_Child = 1081,
            Man406_Cried_Out_Child = 1035,
            Man406_Terrified_Child = 1081,
            Man406_Echo_Cave_Trigger = 0,
        }
        local seen = 0
        for _, actor in ipairs(w.rec.spawnedActors) do
            local pack = expected[actor.uniqueId]
            assert(pack ~= nil, 'the cave spawns no unexpected actor, got ' .. tostring(actor.uniqueId))
            assert(actor.motionPack == pack,
                actor.uniqueId .. ' takes motion pack ' .. pack .. ', got ' .. tostring(actor.motionPack))
            seen = seen + 1
        end

        assert(seen == 6, 'the cave spawns five children and the exit trigger, got ' .. seen)
    end)

    it('spawns one static boundary ring on the landing and enrols it', function()
        local w = makeWorld(CAVE)
        assert(ECHO_RING_BNPC_ID == 190535, 'the cave ring is pinned 190535')
        assert(#w.rec.spawns == 1 and w.rec.spawns[1].bnpcId == ECHO_RING_BNPC_ID
            and w.rec.spawns[1].area == w.area and w.rec.spawns[1].classId == nil
            and w.rec.spawns[1].displayName == nil,
            'onCreate spawns only the cave ring, in its own area, with its pool class and name')

        local ring = w.rec.spawnHandles[ECHO_RING_BNPC_ID]
        local enrolled = false
        for _, member in ipairs(w.rec.directorAdds) do
            if rawequal(member, ring) then enrolled = true end
        end

        assert(enrolled, 'the cave ring joins the director')

        w.ticks(10)
        local ringId = ring.actorId
        assert(opCount(w.rec, function(o) return o.actorId == ringId end) == 0,
            'the cave ring never moves, leashes or changes state')
    end)
end)
