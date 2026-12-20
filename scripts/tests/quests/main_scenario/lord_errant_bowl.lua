-----------------------------------
-- Spec: Lord Errant Bowl of Embers
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')

describe('SimpleContentMan30803 bowl onUpdate contract', function()
    dofile('scripts/enum/battle_npc_spawn.lua')
    dofile('scripts/enum/actor_state.lua')
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/enum/enpc_class.lua')
    dofile('scripts/data/instance_routes.lua')
    dofile('scripts/utils/utils.lua')

    local contentPath = 'scripts/instances/quests/The_Bowl_of_Embers/Lord_Errant.lua'

    local ZONE = bahamut.zone.THE_BOWL_OF_EMBERS
    -- MakeContentBattleNpcActorId packs the spawn slot in the low byte.
    local function contentNpcActorId(spawnSlot)
        return 1073741824 + (ZONE * 524288) + 0x40000 + (spawnSlot % 1000)
    end

    local MAN308 = bahamut.quest.mainScenario.LORD_ERRANT
    local QUEST_ACTOR_ID = bahamut.actorId.QUEST_MASK + MAN308
    local PLAYER_ID = 40001 -- the area:getPlayers() roster entry and the hook player share the actor id
    local HOOK_ID = PLAYER_ID
    local WORLD_MASTER_ID = 1000
    local MINIMUM_HP_LOCK = 114
    local CAPTIVE_HP = 2400
    local AMALJAA_HP = 2400

    local TEXT_BOUND = bahamut.gameMessage.BOUND_BY_DUTY
    local TEXT_UNBOUND = bahamut.gameMessage.UNBOUND_FROM_DUTY
    local TEXT_TIME = bahamut.gameMessage.TIME_REMAINING
    local TEXT_ENTERED = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE
    local TEXT_DISENGAGE = bahamut.gameMessage.M32_TARGET_WILL_DISENGAGED_20_SECONDS
    local TEXT_CAPTIVES = bahamut.gameMessage.M51_STOP_TEMPERED_CAPTIVES
    local TEXT_ENEMY_GROUP = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP
    -- worldMaster rows the message enum does not pin.
    local TEXT_SECONDS = 25019
    local TEXT_WILL_TO_FIGHT = 51002
    -- The hostile captives' display id and the banner's lancer display id.
    local DISPLAY_CAPTIVE = 4000596
    local DISPLAY_LANCER = 3106508
    local CAPTIVES_SIGNAL = 'man308CaptivesStopped'
    local WIN_SIGNAL = bahamut.instance.outcomes.SimpleContentMan30803.winSignal
    local SUBDUED_COUNTER = 0

    local DUTY_LIMIT_S = 30 * 60
    local ENGAGE_DELAY_S = 5
    local SETTLE_DELAY_S = 25
    local SIGNAL_RESEND_S = 5
    -- 32606 reads "disengaged in 20 seconds"; a subdued captive stays past it.
    local CLAIM_RELEASE_S = 20
    local RETRY_PHASE = 15

    local COMPANION_CLASS_ID = 1070005
    local COMPANION_NICKNAME = 'Corwin'
    local COMPANION_MAX_HP = 2400

    local spawn = bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS
    local COMPANION_BNPC_ID = spawn.PATH_COMPANION_1
    -- The landing beside the arena center, and the public southwest approach.
    local LANDING = { x = 2533.785, y = 249.349, z = 2213.483, rot = -1.758 }
    local PUBLIC_EJECT = { x = 1134.053, y = 312.430, z = 830.706, rot = -1.649 }

    -- Each hostile captive pairs with one named Parley captive through the pair's Settled flag.
    local CAPTIVES =
    {
        {
            bnpcId = spawn.TEMPERED_CAPTIVE_1,
            settled = 'MaidSettled',
            introduced = 'MaidIntroduced',
            post = { x = 2526.000, y = 249.500, z = 2222.000 },
        },
        {
            bnpcId = spawn.TEMPERED_CAPTIVE_2,
            settled = 'ElezenSettled',
            introduced = 'ElezenIntroduced',
            post = { x = 2534.000, y = 249.500, z = 2225.000 },
        },
        {
            bnpcId = spawn.TEMPERED_CAPTIVE_3,
            settled = 'MidlanderSettled',
            introduced = 'MidlanderIntroduced',
            post = { x = 2542.000, y = 249.500, z = 2222.000 },
        },
    }

    local WAVE =
    {
        { bnpcId = spawn.AMALJAA_LANCER_1, post = { x = 2529.000, y = 249.500, z = 2231.000 } },
        { bnpcId = spawn.AMALJAA_LANCER_2, post = { x = 2539.000, y = 249.500, z = 2231.000 } },
        { bnpcId = spawn.AMALJAA_ARCHER_1, post = { x = 2534.000, y = 249.500, z = 2236.000 } },
        { bnpcId = spawn.AMALJAA_AUGUR_1,  post = { x = 2534.000, y = 249.500, z = 2238.500 } },
    }
    local WAVE_POST = {}
    for _, member in ipairs(WAVE) do WAVE_POST[member.bnpcId] = member.post end

    local NAMED_CAPTIVES =
    {
        { classId = bahamut.enpcClass.TEMPERED_LALAFELL_MAID, uniqueId = 'Man308_Tempered_Lalafell_Maid', x = 2524.080, y = 248.197, z = 2219.057, rot = 2.059 },
        { classId = bahamut.enpcClass.TEMPERED_ELEZEN,        uniqueId = 'Man308_Tempered_Elezen',        x = 2533.955, y = 249.017, z = 2228.390, rot = -2.284 },
        { classId = bahamut.enpcClass.TEMPERED_MIDLANDER,     uniqueId = 'Man308_Tempered_Midlander',     x = 2543.923, y = 248.934, z = 2218.967, rot = -1.439 },
    }

    local function approx(a, b, eps)
        return type(a) == 'number' and math.abs(a - b) <= (eps or 0.001)
    end

    local function isTag(tag) return function(o) return o.tag == tag end end
    local function isMsgId(id) return function(o) return o.tag == 'msg' and o.id == id end end
    local function isMsgFrom(owner, id)
        return function(o) return o.tag == 'msg' and o.owner == owner and o.id == id end
    end
    local function isSignal(name) return function(o) return o.tag == 'signal' and o.name == name end end
    local function isDespawn(actorId) return function(o) return o.tag == 'despawn' and o.actorId == actorId end end
    local function isMoveOf(actorId) return function(o) return o.tag == 'moveto' and o.actorId == actorId end end
    local function isClearEnmityOf(actorId) return function(o) return o.tag == 'clearenmity' and o.actorId == actorId end end
    local function isUnattackable(actorId)
        return function(o) return o.tag == 'setattackable' and o.actorId == actorId and o.value == false end
    end
    local function isAttackableOp(actorId)
        return function(o) return o.tag == 'setattackable' and o.actorId == actorId end
    end
    local function isEngageOf(actorId, target)
        return function(o) return o.tag == 'engage' and o.actor == actorId and o.target == target end
    end
    local function isCompanionEngage(w, target)
        return isEngageOf(w.companion.actorId, target)
    end
    local function isWillToFight(count)
        return function(o)
            return o.tag == 'msg' and o.id == TEXT_WILL_TO_FIGHT and o.owner == WORLD_MASTER_ID
                and o.logType == bahamut.messageType.SYSTEM
                and o.params[1] == DISPLAY_CAPTIVE and o.params[2] == count
        end
    end
    local function isSetFlag(name, value)
        return function(o) return o.tag == 'setflag' and o.name == name and o.value == value end
    end
    local function isSetCounter(value)
        return function(o) return o.tag == 'setcounter' and o.counter == SUBDUED_COUNTER and o.value == value end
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

    local function makeHandle(id, rec)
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
            self.positionX, self.positionY, self.positionZ = x, y, z
        end
        return a
    end

    -- _enmity is the engine's enmity table and _engaged the combatEngaged mirror
    -- isEngaged reads; the world copies one onto the other after each tick.
    local function promote(a, rec, post, maxHp)
        a.positionX, a.positionY, a.positionZ = post.x, post.y or LANDING.y, post.z
        a._enmity = false
        a._engaged = false
        a._maxHp = maxHp
        a._hp = maxHp
        a.isEngaged = function(self) return self._engaged == true end
        a.clearEnmity = function(self)
            self._enmity = false
            rec.ops[#rec.ops + 1] = { tag = 'clearenmity', actorId = self.actorId }
        end
        a.setAttackable = function(self, value)
            rec.ops[#rec.ops + 1] = { tag = 'setattackable', actorId = self.actorId, value = value }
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

    -- The default world is a landed run at Prog 25 with the ritual scenes seen.
    -- ritualSeen = false models the ticks under the waiter's scenes.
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
            prog = opts.prog or 25,
        }
        if opts.ritualSeen ~= false then
            rec.charVars.RitualSeen = true
        end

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

        local worldManager = {}
        -- A wave member lands on the roster at its row the tick it spawns; the
        -- captives are walked onto the roster after onCreate.
        worldManager.spawnBattleNpcById = function(bnpcId, spawnArea, classId, displayName)
            assert(type(bnpcId) == 'number',
                'spawnBattleNpcById needs a pinned battle npc id; is battle_npc_spawn.lua regenerated?')
            rec.spawnIds[#rec.spawnIds + 1] = bnpcId
            rec.spawns[#rec.spawns + 1] =
            { bnpcId = bnpcId, area = spawnArea, classId = classId, displayName = displayName }
            if opts.noCompanion and bnpcId == COMPANION_BNPC_ID then
                return nil
            end

            local handle = makeHandle(contentNpcActorId(bnpcId), rec)
            rec.spawnHandles[bnpcId] = handle
            if WAVE_POST[bnpcId] ~= nil then
                promote(handle, rec, WAVE_POST[bnpcId], AMALJAA_HP)
                promoted[#promoted + 1] = handle
                area._mobs[#area._mobs + 1] = handle
            end

            return handle
        end
        worldManager.warpToPublicArea = function(_self, actor, x, y, z, rot)
            rec.ops[#rec.ops + 1] =
            { tag = 'warpPublic', actorId = actor and actor.actorId, x = x, y = y, z = z, rot = rot }
        end
        -- The engine's non-lethal removal drops the member from the live roster.
        worldManager.despawnActor = function(a, b)
            local actorId = type(a) == 'table' and b or a
            rec.ops[#rec.ops + 1] = { tag = 'despawn', actorId = actorId }
            for index, mob in ipairs(area._mobs) do
                if mob.actorId == actorId then
                    table.remove(area._mobs, index)
                    break
                end
            end
        end

        env.getWorldMaster = function() return { actorId = WORLD_MASTER_ID } end
        env.getWorldManager = function() return worldManager end
        env.sendSignal = function(name)
            rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
        end
        -- The hook's full player handle. The roster entry has no quest surface,
        -- so every quest read and write must name this handle.
        local hookPlayer = { actorId = HOOK_ID }
        local ownedQuest = { questId = MAN308 }
        ownedQuest.setCounter = function(_self, counter, value)
            rec.ops[#rec.ops + 1] = { tag = 'setcounter', counter = counter, value = value }
        end
        hookPlayer.getQuest = function(_self, id)
            if id == MAN308 then
                return ownedQuest
            end

            return nil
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
                    counters = { captivesSubdued = SUBDUED_COUNTER },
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
                    getCharVar = function(_self, subject, name)
                        assertHookSubject(subject, 'getCharVar')
                        return rec.charVars[name]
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
            displayName = bahamut.displayName,
            battleNpcSpawn = bahamut.battleNpcSpawn,
            actorId = bahamut.actorId,
            quest = bahamut.quest,
            enpcClass = bahamut.enpcClass,
            zone = bahamut.zone,
            actorState = bahamut.actorState,
            instance = bahamut.instance,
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
        -- assist and follow are the real helpers; engage stays the recording fake.
        local engageTarget = env.bahamut.ally.engageTarget
        local allyChunk, allyErr = loadfile('scripts/globals/ally.lua')
        assert(allyChunk, 'failed to loadfile ally: ' .. tostring(allyErr))
        setfenv(allyChunk, env)
        allyChunk()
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
            local handle = makeHandle(60000 + #rec.spawnedActors, rec)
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
            instanceActors[handle.actorId] = handle
            return handle
        end
        -- The wave joins the roster through the area's own director handle, not
        -- the one onCreate was handed.
        area.getContentDirector = function() return director end

        local chunk, err = loadfile(contentPath)
        assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
        setfenv(chunk, env)
        bahamut.test.content.load(env)
        local content = chunk()
        assert(type(content) == 'table' and type(content.onUpdate) == 'function',
            'the content chunk returns a table with onUpdate')

        local w = { content = content, rec = rec, area = area, dead = false, elapsed = 0 }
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
        hookPlayer.getActorInInstance = function(_self, actorId) return instanceActors[actorId] end
        hookPlayer.isDead = function() return w.dead end

        content.onCreate(hookPlayer, area, director)

        -- The engine's contentRoster entry: positions and, while an attack is
        -- active, the target id. It has no disengage and no quest surface.
        local player = { actorId = PLAYER_ID, positionX = LANDING.x, positionY = LANDING.y, positionZ = LANDING.z }
        area._players = { player }
        -- Disengage ends the active attack, so the roster entry drops its target.
        hookPlayer.disengage = function(self)
            rec.ops[#rec.ops + 1] = { tag = 'disengage', actorId = self.actorId }
            player.target = nil
        end

        local captives = {}
        for index, captive in ipairs(CAPTIVES) do
            local handle = rec.spawnHandles[captive.bnpcId]
            assert(handle, 'onCreate should have spawned battle npc ' .. tostring(captive.bnpcId))
            promote(handle, rec, captive.post, CAPTIVE_HP)
            captives[index] = handle
            promoted[#promoted + 1] = handle
            area._mobs[#area._mobs + 1] = handle
        end

        local companion = rec.spawnHandles[COMPANION_BNPC_ID]
        if companion ~= nil then
            promote(companion, rec, { x = LANDING.x - 2.0, z = LANDING.z }, COMPANION_MAX_HP)
            instanceActors[companion.actorId] = companion
            area._allies[#area._allies + 1] = companion
            promoted[#promoted + 1] = companion
        end

        w.hookPlayer, w.director, w.player, w.ownedQuest = hookPlayer, director, player, ownedQuest
        w.captives, w.companion = captives, companion
        w.maid, w.elezen, w.midlander = captives[1], captives[2], captives[3]
        w.set = function(name, value) rec.charVars[name] = value end
        -- The waiter owns every Prog move; the tick only reads it.
        w.setProg = function(prog) rec.prog = prog end
        w.tick = function()
            w.elapsed = w.elapsed + 1
            content.onUpdate(hookPlayer, area)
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
        -- An engagement the engine starts on its own, as when the player strikes a captive.
        w.engineEngage = function(actor)
            actor._enmity = true
            actor._engaged = true
        end
        w.floor = function(actor) actor._hp = 1 end
        -- A defeated roster member drops out of area:getMobs().
        w.kill = function(actor)
            for index, mob in ipairs(area._mobs) do
                if mob == actor then
                    table.remove(area._mobs, index)
                    break
                end
            end
        end
        w.wave = function()
            local members = {}
            for _, member in ipairs(WAVE) do
                members[#members + 1] = rec.spawnHandles[member.bnpcId]
            end

            return members
        end
        -- Settles every pair by hand: the first tick stops the captives, the
        -- second opens the wave. The Prog stays 25 for the whole duty.
        w.openWave = function()
            for _, captive in ipairs(CAPTIVES) do rec.charVars[captive.settled] = true end

            w.tick()
            w.tick()
            return w.elapsed
        end
        w.abort = function() content.onAbort(hookPlayer, area, director) end
        w.mark = function() return #rec.ops end
        return w
    end

    local function assertFail(w, from, eject, label)
        local iPhase = opIndex(w.rec, function(o)
            return o.tag == 'setphase' and o.questActorId == QUEST_ACTOR_ID and o.phase == RETRY_PHASE
        end, from)
        local iUnbound = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND), from)
        local iFinished = opIndex(w.rec, isTag('contentFinished'), from)
        assert(iPhase and iUnbound and iFinished and iPhase < iUnbound and iUnbound < iFinished,
            label .. ' keeps the pinned order: journal 15, unbind line, contentFinished')

        local iWarp = opIndex(w.rec, isTag('warpPublic'), from)
        if eject then
            assert(iWarp ~= nil and iFinished < iWarp, label .. ' ejects after the content closes')
            local warp = w.rec.ops[iWarp]
            assert(warp.actorId == HOOK_ID and approx(warp.x, PUBLIC_EJECT.x) and approx(warp.y, PUBLIC_EJECT.y)
                and approx(warp.z, PUBLIC_EJECT.z) and approx(warp.rot, PUBLIC_EJECT.rot),
                label .. ' ejects the starter to the public southwest approach')
        else
            assert(iWarp == nil, label .. ' ejects no one')
        end

        assert(opCount(w.rec, function(o) return o.tag == 'setcharvar' and o.name == 'Prog' end) == 0,
            label .. ' never writes the Prog')
    end

    -- Guards the roster: three hostiles off their spawn rows with the floor,
    -- the three named captives on their points, the player's own companion held
    -- passive, and a retry that starts every pair fresh under a kept RitualSeen.
    it('onCreate spawns the captives, the named captives and the companion', function()
        local w = makeWorld(
            {
                charVars =
                {
                    MaidIntroduced = true,
                    ElezenIntroduced = true,
                    MidlanderIntroduced = true,
                    MaidSettled = true,
                    ElezenSettled = true,
                    MidlanderSettled = true,
                    CaptivesStopped = true,
                    ParleyUnlockShown = true,
                    ParleyWinSeen = true,
                    ParleyTutorialSeen = true,
                },
            })
        local rec = w.rec

        assert(#rec.spawnIds == #CAPTIVES + 1, 'three captives and the companion spawn off their rows, got '
            .. #rec.spawnIds)
        for index, captive in ipairs(CAPTIVES) do
            assert(rec.spawnIds[index] == captive.bnpcId, 'captive ' .. index .. ' is battle npc ' .. captive.bnpcId)
            assert(rec.spawns[index].classId == nil and rec.spawns[index].displayName == nil,
                'captive ' .. index .. ' keeps its pool class and name')
            local actorId = w.captives[index].actorId
            assert(opCount(rec, function(o)
                return o.tag == 'setmod' and o.actorId == actorId and o.mod == MINIMUM_HP_LOCK and o.val == 1
            end) == 1, 'captive ' .. index .. ' takes the HP floor of 1')
            assert(opCount(rec, function(o)
                return o.tag == 'changestate' and o.actorId == actorId and o.state == bahamut.actorState.ACTIVE
            end) == 1, 'captive ' .. index .. ' renders hostile')
        end

        local companionSpawn = rec.spawns[#CAPTIVES + 1]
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

        assert(#rec.spawnedActors == #NAMED_CAPTIVES, 'the three named captives spawn by class')
        for index, expected in ipairs(NAMED_CAPTIVES) do
            local got = rec.spawnedActors[index]
            assert(got.classId == expected.classId and got.uniqueId == expected.uniqueId
                and approx(got.x, expected.x) and approx(got.y, expected.y) and approx(got.z, expected.z)
                and approx(got.rot, expected.rot) and (got.motionPack or 0) == 0,
                'named captive ' .. index .. ' is ' .. expected.uniqueId .. ' on its point')
        end

        for _, name in ipairs(
            { 'MaidIntroduced', 'ElezenIntroduced', 'MidlanderIntroduced', 'MaidSettled', 'ElezenSettled',
                'MidlanderSettled', 'CaptivesStopped', 'ParleyUnlockShown', 'ParleyWinSeen',
            }) do
            assert(opCount(rec, isSetFlag(name, false)) == 1 and rec.charVars[name] == false,
                'onCreate clears ' .. name)
        end

        assert(opCount(rec, function(o) return o.tag == 'setflag' and o.name == 'ParleyTutorialSeen' end) == 0
            and rec.charVars.ParleyTutorialSeen == true,
            'the tutorial flag holds for the quest\'s whole run')
        assert(opCount(rec, function(o) return o.tag == 'setflag' and o.name == 'RitualSeen' end) == 0
            and rec.charVars.RitualSeen == true,
            'a relaunch keeps the ritual scenes seen')
        assert(opCount(rec, isTag('setcharvar')) == 0, 'onCreate writes flags and the counter alone, no CharVar')
        assert(opCount(rec, isSetCounter(0)) == 1, 'onCreate resets the subdued counter')
        assert(#rec.directorAdds == 1 + 1 + 1 + #NAMED_CAPTIVES + #CAPTIVES,
            'the director rosters the player, itself, the companion, the named captives and the hostiles')
        assert(rec.ops[#rec.ops].tag == 'startContentGroup', 'the content group starts last')
        assert(opCount(rec, isTag('msg')) == 0 and opCount(rec, isTag('signal')) == 0,
            'onCreate sends nothing')
    end)

    it('fails a run with no companion, ejecting the player', function()
        local w = makeWorld({ noCompanion = true })
        assertFail(w, 0, true, 'a companionless run')
        assert(opCount(w.rec, isTag('startContentGroup')) == 0, 'a companionless run starts no group')
        local mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'a finished run ticks nothing')
    end)

    -- Guards the ritual gate: the waiter plays the summoning scenes on the
    -- landing, and nothing prints or settles until it marks them seen.
    it('prints nothing before the ritual is seen', function()
        local w = makeWorld({ ritualSeen = false })
        w.floor(w.maid)
        w.set('ElezenSettled', true)
        w.ticks(5)
        assert(opCount(w.rec, isTag('msg')) == 0 and opCount(w.rec, isTag('signal')) == 0,
            'the ticks under the ritual print and raise nothing')
        assert(opCount(w.rec, isDespawn(w.elezen.actorId)) == 0 and opCount(w.rec, isAttackableOp(w.maid.actorId)) == 0,
            'no pair settles under the ritual')
        w.set('RitualSeen', true)
        local mark = w.mark()
        w.tick()
        local iBound = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_BOUND), mark)
        local iCaptives = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_CAPTIVES), mark)
        assert(iBound and iCaptives and iBound < iCaptives, 'the first tick after the ritual opens the duty')
        assert(opCount(w.rec, isWillToFight(1), mark) == 1 and opCount(w.rec, isDespawn(w.elezen.actorId), mark) == 1,
            'the held floor and the held Parley win settle on that tick')
    end)

    -- Guards the entry lines in the retail order after the transfer's own
    -- entered-instance line: the captive phase states the duty and its objective, with no clock.
    it('sends the entry lines once, in the retail order', function()
        local w = makeWorld()
        w.tick()
        assert(opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_ENTERED)) == nil,
            'the entered-instance line is the transfer\'s, never the tick\'s')
        local iBound = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_BOUND))
        local iCaptives = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_CAPTIVES))
        assert(iBound and iCaptives and iBound < iCaptives, 'the entry states the duty, then the objective')
        assert(w.rec.ops[iCaptives].params.n == 0 and w.rec.ops[iCaptives].logType == bahamut.messageType.SYSTEM,
            'the objective is a bare system line')
        assert(opCount(w.rec, isTag('msg')) == 2, 'the captive phase opens with the two lines alone')
        assert(opCount(w.rec, isMsgId(TEXT_TIME)) == 0, 'the captive phase has no clock')
        local mark = w.mark()
        w.ticks(3)
        assert(opCount(w.rec, isTag('msg'), mark) == 0, 'a later tick repeats no entry line')

        -- A relaunch after a wave-phase failure carries every captive flag of the
        -- failed run; onCreate clears them, so the same two lines open the captive phase.
        local relaunch = makeWorld(
            {
                charVars =
                {
                    MaidSettled = true,
                    ElezenSettled = true,
                    MidlanderSettled = true,
                    CaptivesStopped = true,
                },
            })
        relaunch.tick()
        local iRelaunchBound = opIndex(relaunch.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_BOUND))
        local iRelaunchCaptives = opIndex(relaunch.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_CAPTIVES))
        assert(iRelaunchBound and iRelaunchCaptives and iRelaunchBound < iRelaunchCaptives
            and opCount(relaunch.rec, isTag('msg')) == 2,
            'a relaunch states the duty, then the captive objective')
        assert(opCount(relaunch.rec, isMsgId(TEXT_ENEMY_GROUP)) == 0 and #relaunch.rec.spawnIds == #CAPTIVES + 1,
            'a relaunch restarts the captive phase, not the wave')
    end)

    -- Guards the non-lethal withdrawal: the count line, the claim release as the captive gives
    -- up, out of combat for good, the counter, and the pair's Settled flag.
    it('withdraws a captive at the floor and settles its pair', function()
        local w = makeWorld()
        w.tick()
        local maid, elezen = w.maid, w.elezen
        maid.positionX, maid.positionZ = w.player.positionX + 3.0, w.player.positionZ
        w.player.target = maid.actorId
        w.floor(maid)
        local mark = w.mark()
        w.tick()
        local withdrawnAt = w.elapsed

        local iCount = opIndex(w.rec, isWillToFight(1), mark)
        local iRelease = opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_DISENGAGE), mark)
        local iClear = opIndex(w.rec, isClearEnmityOf(maid.actorId), mark)
        local iUnattackable = opIndex(w.rec, isUnattackable(maid.actorId), mark)
        local iDisengage = opIndex(w.rec, isTag('disengage'), mark)
        local iCounter = opIndex(w.rec, isSetCounter(1), mark)
        local iSettled = opIndex(w.rec, isSetFlag('MaidSettled', true), mark)
        assert(iCount and iRelease and iClear and iUnattackable and iDisengage and iCounter and iSettled
            and iCount < iRelease and iRelease < iClear and iClear < iUnattackable and iUnattackable < iDisengage
            and iDisengage < iCounter and iCounter < iSettled,
            'the withdrawal prints 51002 and 32606, clears enmity, turns unattackable, disengages, '
            .. 'counts, then settles the pair')
        assert(w.rec.ops[iRelease].params.n == 0, 'the claim-release line carries no parameter')
        assert(opCount(w.rec, isAttackableOp(maid.actorId)) == 1, 'the captive turns unattackable once')
        assert(w.player.target == nil, 'the disengage drops the active attack')
        assert(opCount(w.rec, isSignal(CAPTIVES_SIGNAL)) == 0, 'one pair raises no captives signal')
        assert(opCount(w.rec, function(o) return o.tag == 'setflag' and o.name ~= 'MaidSettled' end, mark) == 0,
            'the other pairs hold')

        w.floor(elezen)
        mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isWillToFight(1), mark) == 1, 'the second withdrawal prints count 1 again')
        assert(opCount(w.rec, isUnattackable(elezen.actorId), mark) == 1, 'the second captive turns unattackable')
        assert(opCount(w.rec, isTag('disengage'), mark) == 0, 'no disengage when the owner targets no captive')
        assert(opCount(w.rec, isSetCounter(2), mark) == 1, 'the counter reaches 2')
        assert(opCount(w.rec, isSetFlag('ElezenSettled', true), mark) == 1, 'the second withdrawal settles its pair')

        local function assertStays(label)
            for _, mob in ipairs({ maid, elezen }) do
                assert(opCount(w.rec, isDespawn(mob.actorId)) == 0, label .. ': the captive is never removed')
                assert(opCount(w.rec, isMoveOf(mob.actorId)) == 0, label .. ': the captive never walks')
                assert(opCount(w.rec, isClearEnmityOf(mob.actorId)) == 1
                    and opCount(w.rec, isAttackableOp(mob.actorId)) == 1,
                    label .. ': the withdrawal alone touches its enmity and its attackability')
            end
        end
        w.tickTo(withdrawnAt + CLAIM_RELEASE_S)
        assertStays('20 s on')
        w.tickTo(withdrawnAt + 60)
        assertStays('60 s on')
        assert(opCount(w.rec, function(o) return o.tag == 'msg' and o.id == TEXT_WILL_TO_FIGHT end) == 2,
            'a withdrawn captive counts once')
    end)

    -- Guards the Parley route's field: a pair the handler settled drops its
    -- live hostile with no line, once, and a withdrawn hostile is left alone.
    it('drops a Parley-settled pair\'s hostile silently, once', function()
        local w = makeWorld()
        w.tick()
        w.set('MaidSettled', true)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isDespawn(w.maid.actorId), mark) == 1, 'the settled pair\'s hostile is removed')
        assert(opCount(w.rec, isTag('msg'), mark) == 0 and opCount(w.rec, isAttackableOp(w.maid.actorId)) == 0
            and opCount(w.rec, isClearEnmityOf(w.maid.actorId)) == 0,
            'the removal prints nothing and touches no combat state')
        assert(opCount(w.rec, isTag('setcounter'), mark) == 0, 'a Parley win counts no subdued captive')
        assert(opCount(w.rec, isTag('despawn'), mark) == 1, 'the other hostiles stay')
        w.ticks(5)
        assert(opCount(w.rec, isTag('despawn')) == 1, 'the removal never repeats')

        w.floor(w.elezen)
        mark = w.mark()
        w.tick()
        assert(opCount(w.rec, isWillToFight(1), mark) == 1, 'a later withdrawal prints count 1')
        w.set('ElezenSettled', true)
        w.ticks(3)
        assert(opCount(w.rec, isDespawn(w.elezen.actorId)) == 0, 'a withdrawn hostile is never removed')

        local held = makeWorld()
        held.tick()
        held.set('MidlanderSettled', true)
        held.floor(held.midlander)
        mark = held.mark()
        held.tick()
        assert(opCount(held.rec, isDespawn(held.midlander.actorId), mark) == 1
            and opCount(held.rec, isTag('msg'), mark) == 0 and opCount(held.rec, isAttackableOp(held.midlander.actorId)) == 0,
            'a settled pair\'s hostile at the floor is removed without a withdrawal')
    end)

    -- Guards the captives stop: the tick the last pair settles writes
    -- CaptivesStopped, then raises the signal, and repeats it every 5 s for a
    -- waiter parked on a client event. The Prog never moves.
    it('raises the captives signal once all three pairs settle, then every 5', function()
        local w = makeWorld()
        w.tick()
        w.floor(w.maid)
        w.tick()
        w.set('ElezenSettled', true)
        w.ticks(5)
        assert(opCount(w.rec, isSignal(CAPTIVES_SIGNAL)) == 0, 'two pairs raise nothing')
        assert(opCount(w.rec, isSetFlag('CaptivesStopped', true)) == 0 and w.rec.charVars.CaptivesStopped == false,
            'two pairs stop nothing')
        w.floor(w.midlander)
        local mark = w.mark()
        w.tick()
        local settledAt = w.elapsed
        local iStopped = opIndex(w.rec, isSetFlag('CaptivesStopped', true), mark)
        local iSignal = opIndex(w.rec, isSignal(CAPTIVES_SIGNAL), mark)
        assert(iStopped and iSignal and iStopped < iSignal,
            'the tick the third pair settles writes CaptivesStopped, then raises the signal')
        assert(opCount(w.rec, isSignal(CAPTIVES_SIGNAL)) == 1 and w.rec.charVars.CaptivesStopped == true,
            'the signal on the tick the third pair settles')
        assert(opCount(w.rec, isMsgId(TEXT_ENEMY_GROUP), mark) == 0 and #w.rec.spawnIds == #CAPTIVES + 1,
            'the wave waits for the next tick')
        w.tickTo(settledAt + SIGNAL_RESEND_S - 1)
        assert(opCount(w.rec, isSignal(CAPTIVES_SIGNAL)) == 1, 'no repeat inside 5 s')
        w.tick()
        assert(opCount(w.rec, isSignal(CAPTIVES_SIGNAL)) == 2, 'a repeat 5 s on')
        w.tickTo(settledAt + 2 * SIGNAL_RESEND_S)
        assert(opCount(w.rec, isSignal(CAPTIVES_SIGNAL)) == 3, 'and again 5 s after that')
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0, 'the captive stop raises no win')
        assert(w.rec.prog == 25 and opCount(w.rec, function(o) return o.tag == 'setcharvar' and o.name == 'Prog' end) == 0,
            'the tick never moves the Prog')
    end)

    -- Guards the wave's opening: the first tick after the captives stop spawns
    -- the party hostile and prints the objective alone, once, on Prog 25; the
    -- clock line waits for the engage tick.
    it('opens the Amalj\'aa wave on the tick after the captives stop', function()
        local w = makeWorld()
        w.tick()
        for _, captive in ipairs(CAPTIVES) do w.set(captive.settled, true) end

        w.tick()
        assert(w.rec.charVars.CaptivesStopped == true and #w.rec.spawnIds == #CAPTIVES + 1,
            'the stop tick spawns no wave')
        local mark = w.mark()
        w.tick()
        local rec = w.rec
        assert(#rec.spawnIds == #CAPTIVES + 1 + #WAVE, 'the four Amalj\'aa spawn, got ' .. #rec.spawnIds)
        for index, member in ipairs(WAVE) do
            local bnpcId = rec.spawnIds[#CAPTIVES + 1 + index]
            assert(bnpcId == member.bnpcId, 'wave member ' .. index .. ' is battle npc ' .. member.bnpcId)
            local actorId = rec.spawnHandles[member.bnpcId].actorId
            assert(opCount(rec, function(o)
                return o.tag == 'changestate' and o.actorId == actorId and o.state == bahamut.actorState.ACTIVE
            end, mark) == 1, 'wave member ' .. index .. ' renders hostile')
            assert(rec.directorAdds[#rec.directorAdds - #WAVE + index] == rec.spawnHandles[member.bnpcId],
                'wave member ' .. index .. ' joins the director roster')
        end

        local iObjective = opIndex(rec, isMsgFrom(WORLD_MASTER_ID, TEXT_ENEMY_GROUP), mark)
        assert(iObjective ~= nil, 'the wave states the objective')
        local objective = rec.ops[iObjective]
        assert(objective.params.n == 2 and objective.params[1] == DISPLAY_LANCER and objective.params[2] == 2
            and objective.logType == bahamut.messageType.SYSTEM,
            'the objective names (3106508, 2)')
        assert(opCount(rec, isTag('msg'), mark) == 1, 'the wave opens with the objective alone')
        assert(opCount(rec, isMsgId(TEXT_TIME), mark) == 0, 'the objective tick prints no clock')
        assert(opCount(rec, isMsgFrom(WORLD_MASTER_ID, TEXT_BOUND)) == 1, 'the duty line is not repeated')
        assert(opCount(rec, isSignal(CAPTIVES_SIGNAL), mark) == 0, 'the wave tick raises no second captives signal')
        assert(rec.prog == 25 and opCount(rec, function(o) return o.tag == 'setcharvar' and o.name == 'Prog' end) == 0,
            'the wave opens on Prog 25')
        local openAt = w.elapsed
        mark = w.mark()
        w.tickTo(openAt + ENGAGE_DELAY_S - 1)
        assert(opCount(rec, isTag('msg'), mark) == 0 and #rec.spawnIds == #CAPTIVES + 1 + #WAVE,
            'a later tick opens no second wave')
    end)

    -- Guards the clock line: 30 minutes prints with the first enemy action, the
    -- engage tick five ticks after the objective, once, ahead of the engage.
    it('prints the thirty-minute clock on the engage tick, once', function()
        local w = makeWorld()
        local openAt = w.openWave()
        w.tickTo(openAt + ENGAGE_DELAY_S - 1)
        assert(opCount(w.rec, isMsgId(TEXT_TIME)) == 0, 'the standing wave has no clock')
        local mark = w.mark()
        w.tick()
        local iTime = opIndex(w.rec, isTimeLeft(TEXT_TIME, 30), mark)
        local iEngage = opIndex(w.rec, isTag('engage'), mark)
        assert(iTime and iEngage and iTime < iEngage, 'the clock prints on the engage tick, before the engage')
        local clock = w.rec.ops[iTime]
        assert(clock.owner == WORLD_MASTER_ID and clock.logType == bahamut.messageType.SYSTEM and clock.params.n == 1,
            'the clock is a world-master system line with the minutes alone')
        assert(opCount(w.rec, isTag('msg'), mark) == 1, 'the engage tick prints the clock alone')
        w.ticks(10)
        assert(opCount(w.rec, isMsgId(TEXT_TIME)) == 1, 'the clock never repeats')
    end)

    -- Guards the Prog gate: the duty ticks on Prog 25 alone, so a run landed
    -- early or one the waiter has closed settles and prints nothing.
    it('ticks nothing on a Prog other than 25', function()
        local w = makeWorld({ prog = 15 })
        w.floor(w.maid)
        w.set('ElezenSettled', true)
        local mark = w.mark()
        w.ticks(5)
        assert(#w.rec.ops == mark, 'a run under Prog 15 records nothing')
        w.setProg(25)
        mark = w.mark()
        w.tick()
        assert(opIndex(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_BOUND), mark) ~= nil, 'the first tick on Prog 25 opens the duty')
        assert(opCount(w.rec, isWillToFight(1), mark) == 1 and opCount(w.rec, isDespawn(w.elezen.actorId), mark) == 1,
            'the held floor and the held Parley win settle on that tick')

        local won = makeWorld()
        local openAt = won.openWave()
        won.setProg(35)
        mark = won.mark()
        won.tickTo(openAt + ENGAGE_DELAY_S + SETTLE_DELAY_S + SIGNAL_RESEND_S)
        assert(#won.rec.ops == mark, 'a run the waiter has closed records nothing')
    end)

    -- Guards the engage: every live Amalj'aa is sent at the owner five ticks
    -- after the objective, once, and the companion joins one within reach.
    it('engages the wave on the owner five ticks after the objective', function()
        local w = makeWorld()
        local openAt = w.openWave()
        local isEngage = function(o) return o.tag == 'engage' and o.target == PLAYER_ID end
        w.tickTo(openAt + ENGAGE_DELAY_S - 1)
        assert(opCount(w.rec, isEngage) == 0, 'the wave stands for 4 s')
        w.tick()
        assert(opCount(w.rec, isEngage) == #WAVE, 'every Amalj\'aa engages at 5 s')
        for _, mob in ipairs(w.wave()) do
            assert(opCount(w.rec, isEngageOf(mob.actorId, PLAYER_ID)) == 1, 'each Amalj\'aa engages once')
        end

        w.ticks(5)
        assert(opCount(w.rec, isEngage) == #WAVE, 'the engage never repeats')
        assert(opCount(w.rec, isTag('engage')) == #WAVE, 'the companion holds on a wave out of reach')

        local lancer = w.wave()[1]
        lancer.positionX, lancer.positionZ = w.player.positionX + 3.0, w.player.positionZ
        w.tick()
        assert(opCount(w.rec, isCompanionEngage(w, lancer.actorId)) == 1,
            'an engaged Amalj\'aa within reach draws the companion')
    end)

    -- Guards the reminder schedule from the objective: the 30-minute clock on
    -- the engage tick, 20, 10 and 5 minutes left, then the 30-second line, each once.
    it('reminds at 20, 10 and 5 minutes and 30 seconds left, once each', function()
        local w = makeWorld()
        local openAt = w.openWave()
        local function reminders(id, value)
            return opCount(w.rec, isTimeLeft(id, value))
        end
        local schedule =
        {
            { second = ENGAGE_DELAY_S,    id = TEXT_TIME,    value = 30 },
            { second = 600,               id = TEXT_TIME,    value = 20 },
            { second = 1200,              id = TEXT_TIME,    value = 10 },
            { second = 1500,              id = TEXT_TIME,    value = 5 },
            { second = DUTY_LIMIT_S - 30, id = TEXT_SECONDS, value = 30 },
        }
        for _, step in ipairs(schedule) do
            w.tickTo(openAt + step.second - 1)
            assert(reminders(step.id, step.value) == 0, step.id .. ' (' .. step.value .. ') waits for '
                .. step.second .. ' s')
            w.tick()
            assert(reminders(step.id, step.value) == 1, step.id .. ' (' .. step.value .. ') fires at '
                .. step.second .. ' s')
        end

        w.tickTo(openAt + DUTY_LIMIT_S - 1)
        for _, step in ipairs(schedule) do
            assert(reminders(step.id, step.value) == 1, step.id .. ' (' .. step.value .. ') fires once')
        end
    end)

    -- Guards the timeout: 30 minutes from the objective the fail runs once, in
    -- the pinned order, with the eject and no CharVar for the waiter.
    it('fails the duty at the thirty-minute wall', function()
        local w = makeWorld()
        local openAt = w.openWave()
        w.tickTo(openAt + DUTY_LIMIT_S - 1)
        assert(opCount(w.rec, isTag('contentFinished')) == 0 and opCount(w.rec, isTag('setphase')) == 0,
            'the duty runs to its wall')
        local mark = w.mark()
        w.tick()
        assertFail(w, mark, true, 'the timeout')
        assert(opCount(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND)) == 1, 'the timeout unbinds once')
        assert(opCount(w.rec, isTag('setcharvar')) == 0, 'the timeout records no CharVar')
        mark = w.mark()
        w.ticks(3)
        assert(#w.rec.ops == mark, 'the fail runs once')
    end)

    -- Guards the win: the engaged wave gone from the roster raises the duty
    -- signal 25 s on, then every 5 s until the waiter closes the duty.
    it('raises the win signal 25 seconds after the last Amalj\'aa drops, then every 5', function()
        local w = makeWorld()
        local openAt = w.openWave()
        w.tickTo(openAt + ENGAGE_DELAY_S)
        local wave = w.wave()
        for index = 1, #wave - 1 do w.kill(wave[index]) end

        w.ticks(SETTLE_DELAY_S + 5)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0, 'a standing Amalj\'aa holds the win')
        w.kill(wave[#wave])
        w.tick()
        local settledAt = w.elapsed
        w.tickTo(settledAt + SETTLE_DELAY_S - 1)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0, 'nothing for 24 s')
        w.tick()
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 1, 'the signal at 25 s')
        w.tickTo(settledAt + SETTLE_DELAY_S + SIGNAL_RESEND_S - 1)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 1, 'no repeat inside 5 s')
        w.tick()
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 2, 'a repeat 5 s on')
        w.tickTo(settledAt + SETTLE_DELAY_S + 2 * SIGNAL_RESEND_S)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 3, 'and again 5 s after that')
        assert(opCount(w.rec, isTag('contentFinished')) == 0 and opCount(w.rec, isMsgId(TEXT_UNBOUND)) == 0,
            'the waiter, not the tick, ends the duty')
    end)

    -- Guards the engage gate on the win: a roster empty before the engage
    -- settles from the engage tick, so a late spawn never reads as a win.
    it('waits for the engage before an empty roster counts as a win', function()
        local w = makeWorld()
        local openAt = w.openWave()
        for _, mob in ipairs(w.wave()) do w.kill(mob) end

        w.tickTo(openAt + ENGAGE_DELAY_S + SETTLE_DELAY_S - 1)
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 0, 'the settle delay counts from the engage tick')
        w.tick()
        assert(opCount(w.rec, isSignal(WIN_SIGNAL)) == 1, 'the signal 25 s after the engage tick')
    end)

    -- Guards the knockout fail: the duty releases without an eject, in either phase.
    it('fails the duty when the player is knocked out, without an eject', function()
        for _, case in ipairs(
            {
                { open = false, label = 'the captive-phase knockout' },
                { open = true,  label = 'the wave-phase knockout' },
            }) do
            local w = makeWorld()
            w.ticks(3)
            if case.open then w.openWave() end

            w.dead = true
            local mark = w.mark()
            w.tick()
            assertFail(w, mark, false, case.label)
            assert(opCount(w.rec, isMsgFrom(WORLD_MASTER_ID, TEXT_UNBOUND), mark) == 1, case.label .. ' unbinds')
            assert(opCount(w.rec, isTag('setcharvar')) == 0, case.label .. ' records no CharVar')
            mark = w.mark()
            w.ticks(3)
            assert(#w.rec.ops == mark, 'a failed run ticks nothing')
        end
    end)

    it('runs the finisher once on abort', function()
        local w = makeWorld()
        w.ticks(2)
        local mark = w.mark()
        w.abort()
        assertFail(w, mark, true, 'the abort')
        mark = w.mark()
        w.abort()
        assert(#w.rec.ops == mark, 'a second abort records nothing')
        w.ticks(3)
        assert(#w.rec.ops == mark, 'an aborted run ticks nothing')
    end)

    -- Guards the companion hold: it waits until the player engages a captive,
    -- drops a captive that withdraws, and never targets a named captive.
    it('holds the companion until the player engages and drops a withdrawn captive', function()
        local w = makeWorld()
        w.ticks(5)
        assert(opCount(w.rec, isTag('engage')) == 0, 'with no captive engaged the companion never engages')

        w.engineEngage(w.maid)
        w.tick()
        assert(opCount(w.rec, isCompanionEngage(w, w.maid.actorId)) == 1,
            'a captive engaged within range draws the companion')

        w.floor(w.maid)
        local mark = w.mark()
        w.tick()
        assert(opCount(w.rec, function(o)
            return o.tag == 'removeenmity' and o.actorId == w.maid.actorId and o.target == w.companion.actorId
        end, mark) == 1, 'the withdrawn captive strikes the companion from its table')
        assert(opCount(w.rec, function(o) return o.tag == 'clearenmity' and o.actorId == w.companion.actorId end, mark) == 1,
            'the companion drops the withdrawn captive')
        assert(opCount(w.rec, isCompanionEngage(w, w.maid.actorId)) == 1, 'it is not sent back in')
    end)
end)
