-----------------------------------
-- Spec: Marauder class quests
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/data/instance_routes.lua')

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

local MARAUDER = 4
local cityQuest = bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET
local contentAreaType = 1
-- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true }

local function newWalk(zoneId, level, completed, quests)
    return bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = MARAUDER,
            level = level,
            completed = completed or {},
            quests = quests or {},
            gmLevel = 3,
        })
end

local function actorIn(p, zoneId, uniqueId)
    local actorId = p.app:scriptActorId(zoneId, uniqueId)
    assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
    return actorId
end

local function talkTo(p, zoneId, uniqueId)
    return p:trigger(actorIn(p, zoneId, uniqueId), 'talkDefault', 'talk'):expectSucceeded()
end

local function pushOn(p, zoneId, uniqueId)
    return p:trigger(actorIn(p, zoneId, uniqueId), 'pushDefault', 'push'):expectSucceeded()
end

local function moveTo(p, zoneId)
    assert(p.player:gotoZone(zoneId), 'the walk should reach zone ' .. zoneId)
    p:assertZone(zoneId)
end

local function chat(p, text)
    p.last = p.player:sendChat(text)
    p:expectSucceeded()
end

local function progOf(p, questId)
    return p.player:getCharVar('Quest[' .. questId .. ']Prog')
end

local function milestoneOf(questId, milestone)
    return 'Quest[' .. questId .. ']Milestone:' .. milestone
end

local function gameMessageCount(p, textId)
    local count = 0
    local sends = p.last and p.last.clientSends or {}
    for index = 1, #sends do
        local packet = sends[index]
        if messageOpcodes[packet.opcode] and packet.payload[5] + packet.payload[6] * 0x100 == textId then
            count = count + 1
        end
    end

    return count
end

-- The zone-in must carry the production spawn row of a content mob.
local function contentActorId(zoneId, spawnId)
    return 1073741824 + (zoneId * 524288) + 0x40000 + (spawnId % 1000)
end

local function assertSpawned(p, actorId, label)
    local spawned = false
    for index = 1, #p.last.zoneInClientSends do
        local packet = p.last.zoneInClientSends[index]
        spawned = spawned or (packet.opcode == 0x00CA and packet.sourceId == actorId)
    end

    assert(spawned, 'the zone-in must spawn ' .. label .. ' with 0x00CA')
end

-- A mock world around one content script. Spawned mobs reach the area roster only
-- on land(), as the native roster applies a spawn a tick later.
local function newContentWorld(contentPath, contentName, options)
    options = options or {}
    local starterId = 0x100
    local masterId = 0x5FF80001
    local rec = { ops = {}, spawns = {}, members = {}, keyItems = {}, flags = {} }
    local spawned = {}
    local nextActor = 0x4F000001
    local allySpawns = options.allySpawns or {}

    local worldManager = {}
    worldManager.spawnBattleNpcById = function(spawnId)
        rec.spawns[#rec.spawns + 1] = spawnId
        local mob = { actorId = nextActor, spawnId = spawnId, hp = 1000, maxHp = 1000, isAlly = allySpawns[spawnId] == true }
        nextActor = nextActor + 1
        mob.changeState = function(_, state)
            rec.ops[#rec.ops + 1] = { tag = 'state', actor = mob.actorId, state = state }
        end
        mob.getHP = function(self) return self.hp end
        mob.getMaxHP = function(self) return self.maxHp end
        mob.setMod = function(_, modifier, value)
            rec.ops[#rec.ops + 1] = { tag = 'mod', actor = mob.actorId, modifier = modifier, value = value }
        end
        spawned[#spawned + 1] = mob
        return mob
    end
    worldManager.warpToPublicArea = function(_, _, x, y, z, rot)
        rec.ops[#rec.ops + 1] = { tag = 'eject', x = x, y = y, z = z, rot = rot }
    end
    worldManager.changeZone = function(_, _, _, _, _, x, y, z, rot, zoneId)
        rec.ops[#rec.ops + 1] = { tag = 'eject', x = x, y = y, z = z, rot = rot, zoneId = zoneId }
    end

    local env = setmetatable(
        {
            getWorldManager = function() return worldManager end,
            getWorldMaster = function() return { actorId = masterId } end,
            sendSignal = function(name)
                rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
            end,
            Quest = options.Quest or Quest,
            bahamut = setmetatable(
                {
                    ally =
                    {
                        engageTarget = function(actor, target)
                            rec.ops[#rec.ops + 1] = { tag = 'engage', actor = actor.actorId, target = target.actorId }
                        end,
                    },
                    questItems =
                    {
                        has = function(_, itemId) return rec.keyItems[itemId] == true end,
                        giveKeyItem = function(_, itemId)
                            if options.itemRefused then
                                return false
                            end

                            rec.keyItems[itemId] = true
                            rec.ops[#rec.ops + 1] = { tag = 'item', itemId = itemId }
                            return true
                        end,
                    },
                }, { __index = bahamut }),
        }, { __index = _G })

    local chunk, err = loadfile(contentPath)
    assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
    setfenv(chunk, env)
    bahamut.test.content.load(env)
    local content = chunk()

    local starter = { actorId = starterId, dead = false, privateArea = nil }
    -- The run's own quest handle; valid = false stands for an abandoned and re-added quest.
    local questHandle = { valid = true }
    questHandle.isValid = function(self) return self.valid end
    starter.getQuest = function() return questHandle end
    starter.isDead = function(self) return self.dead end
    starter.getPrivateArea = function(self) return self.privateArea end
    local director = {}
    director.addMember = function(_, member)
        rec.members[#rec.members + 1] = member
    end
    director.startContentGroup = function()
        rec.ops[#rec.ops + 1] = { tag = 'group' }
    end

    local function open(contentAreaId)
        local area = { contentAreaId = contentAreaId, runId = contentAreaId, players = { starter }, mobs = {}, allies = {} }
        area.getPlayers = function(self)
            local index = 0
            return function()
                repeat
                    index = index + 1
                until self.players[index] == nil or not self.players[index].dead
                return self.players[index]
            end
        end
        area.getMobs = function(self) return self.mobs end
        area.getAllies = function(self) return self.allies end
        area.getContentDirector = function() return director end
        area.sendGameMessage = function(self, owner, id, _, param, count)
            rec.ops[#rec.ops + 1] = { tag = 'msg', owner = owner, id = id, param = param, count = count, area = self.contentAreaId }
        end
        area.setQuestPhase = function(self, questActorId, phase)
            rec.ops[#rec.ops + 1] = { tag = 'phase', questActorId = questActorId, phase = phase, area = self.contentAreaId }
        end
        area.contentFinished = function(self)
            rec.ops[#rec.ops + 1] = { tag = 'finished', area = self.contentAreaId }
        end

        content.onCreate(starter, area, director)
        starter.privateArea = { name = contentName, type = 0, instance = contentAreaId }
        return area
    end

    local first = open(1)
    local world =
    {
        rec = rec,
        area = first,
        starter = starter,
        director = director,
        content = content,
        open = open,
        spawned = spawned,
        masterId = masterId,
        starterId = starterId,
        quest = questHandle,
    }

    -- Newly spawned mobs and allies join the roster.
    world.land = function(area)
        area = area or first
        for _, mob in ipairs(spawned) do
            if not mob.landed then
                mob.landed = true
                local roster = mob.isAlly and area.allies or area.mobs
                roster[#roster + 1] = mob
            end
        end
    end

    -- A defeated mob drops out of the roster.
    world.kill = function(mob, area)
        area = area or first
        mob.dead = true
        for index, entry in ipairs(area.mobs) do
            if entry == mob then
                table.remove(area.mobs, index)
                break
            end
        end
    end

    world.bySpawn = function(spawnId)
        for _, mob in ipairs(spawned) do
            if mob.spawnId == spawnId then
                return mob
            end
        end

        return nil
    end

    world.tick = function(count, area)
        for _ = 1, count or 1 do
            content.onUpdate(starter, area or first)
        end
    end

    world.tagged = function(tag, contentAreaId)
        local found = {}
        for _, op in ipairs(rec.ops) do
            if op.tag == tag and (contentAreaId == nil or op.area == contentAreaId) then
                found[#found + 1] = op
            end
        end

        return found
    end

    return world
end

-- A failure restores the retry phase once, sends one unbind line and finishes the area once.
local function expectFailure(w, questActorId, retryPhase, eject)
    local phases = w.tagged('phase')
    assert(#phases == 1 and phases[1].phase == retryPhase and phases[1].questActorId == questActorId,
        'a failure restores the journal phase ' .. retryPhase .. ' once')
    local unbound = 0
    for _, op in ipairs(w.tagged('msg')) do
        if op.id == bahamut.gameMessage.UNBOUND_FROM_DUTY then
            unbound = unbound + 1
        end
    end

    assert(unbound == 1, 'a failure sends one unbind line')
    assert(#w.tagged('finished') == 1, 'a failure finishes the content once')
    assert(#w.tagged('eject') == (eject and 1 or 0))
    assert(#w.tagged('signal') == 0, 'a failure never raises the win')
end

-- An owner who left is not touched: no phase, unbind line, warp or win.
local function expectSilentFinish(w, contentAreaId)
    assert(#w.tagged('finished', contentAreaId) == 1, 'the area finishes once')
    assert(#w.tagged('phase') == 0 and #w.tagged('eject') == 0 and #w.tagged('signal') == 0)
    for _, op in ipairs(w.tagged('msg')) do
        assert(op.id ~= bahamut.gameMessage.UNBOUND_FROM_DUTY)
    end
end

-- A replaced run is released without a phase write, win or item: one unbind line, one finish, one warp.
local function expectReleased(w)
    assert(#w.tagged('phase') == 0 and #w.tagged('signal') == 0 and #w.tagged('item') == 0)
    assert(#w.tagged('finished') == 1 and #w.tagged('eject') == 1)
    local unbound = 0
    for _, op in ipairs(w.tagged('msg')) do
        if op.id == bahamut.gameMessage.UNBOUND_FROM_DUTY then
            unbound = unbound + 1
        end
    end

    assert(unbound == 1, 'a release sends one unbind line')
end

-- One talk that plays a scene and moves the quest to the next phase.
local function stepTalk(p, zoneId, uniqueId, questId, eventName, toPhase)
    talkTo(p, zoneId, uniqueId):expectDelegatedEvent(eventName)
    p:advanceEvent():expectSucceeded():expectEnd()
    p:assertPhase(questId, toPhase)
    assert(progOf(p, questId) == toPhase, 'the step holds Prog ' .. toPhase .. ', got ' .. tostring(progOf(p, questId)))
end

-- An off-class talk gets the actor's normal reply, which is answered so it
-- cannot park ahead of the next talk.
local function talkOffClass(p, zoneId, uniqueId, heldEvent)
    talkTo(p, zoneId, uniqueId):expectNoDelegatedEvent(heldEvent)
    local sends = p.last.clientSends
    for index = 1, #sends do
        if sends[index].opcode == 0x131 then
            return
        end
    end

    p:advanceEvent():expectSucceeded():expectEnd()
end

describe('Bloody Baptism walkthrough', function()
    local questId = bahamut.quest.class.marauder.BLOODY_BAPTISM
    local questPath = 'scripts/quests/class/mrd/01_Bloody_Baptism.lua'
    local contentPath = 'scripts/instances/quests/Western_La_Noscea/Bloody_Baptism.lua'
    local directorPath = 'Quest/QuestDirectorExc20001'
    local contentName = 'SimpleContentExc20001'
    local winSignal = 'exc200LemmingsDefeated'
    local limsa = bahamut.zone.LIMSA_LOMINSA_230
    local tower = bahamut.zone.WESTERN_LA_NOSCEA

    local function accept(p)
        talkTo(p, limsa, 'Waekbyrt'):expectDelegatedEvent('processEventWaekbyrtStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
    end

    -- Starts at Nunuba with the quest held at one of its steps.
    local function atNunuba(prog)
        local p = newWalk(limsa, 20, {}, { { id = questId, phase = prog } })
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
        return p
    end

    -- Nunuba's briefing ask and the lead-in scene, then the walk into the tower.
    local function startDuty(p)
        talkTo(p, limsa, 'Nunuba'):expectDelegatedEvent('processEvent015')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
    end

    local function enterDuty(prog)
        local p = atNunuba(prog or 0)
        startDuty(p)
        p:assertZone(tower):assertPrivateArea(contentName, contentAreaType)
        return p
    end

    -- Parks the quest on the win signal and delivers it.
    local function winDuty(p)
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)
        p:driveSignal(winSignal)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
    end

    it('declares the rewards, phases, duty and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 1760 and reward.gil == 20000)
        assert(#reward.items == 1 and reward.items[1].itemId == bahamut.item.IRON_BILL)
        assert(quest.rewards['nunuba:briefed'].npcLinkshells[1] == bahamut.npcLinkshell.ASTALICIA)
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.NUNUBA)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.bloodyBaptism.NUNUBA)
        assert(quest.phases[5].markers[1] == bahamut.journalMarker.bloodyBaptism.OBJECTIVE)
        assert(quest.phases[20].markers[1] == bahamut.journalMarker.bloodyBaptism.NUNUBA2)
        assert(quest.phases[30].enpcs[1].icon == bahamut.questIcon.PLATE)
        assert(quest.offers[1][limsa].Waekbyrt.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        local area = quest.contentAreas.duty
        assert(area.content == contentName and area.actor == 'Exc20001' and area.contentZoneId == tower)
        assert(bahamut.instance.lookup[contentName] == 'Western_La_Noscea/Bloody_Baptism')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer without a city-state story quest', function()
        local p = newWalk(limsa, 20)
        talkTo(p, limsa, 'Waekbyrt'):expectNoDelegatedEvent('processEventWaekbyrtStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 20', function()
        local p = newWalk(limsa, 19, { cityQuest })
        talkTo(p, limsa, 'Waekbyrt'):expectNoDelegatedEvent('processEventWaekbyrtStart')
        p:assertNoQuest(questId)
    end)

    for _, story in ipairs({ bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS, bahamut.quest.mainScenario.CALAMITY_COMETH }) do
        it('offers after story quest ' .. story, function()
            local p = newWalk(limsa, 20, { story })
            talkTo(p, limsa, 'Waekbyrt'):expectDelegatedEvent('processEventWaekbyrtStart')
        end)
    end

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(limsa, 20, { cityQuest })
        talkTo(p, limsa, 'Waekbyrt'):expectDelegatedEvent('processEventWaekbyrtStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('accepts at Waekbyrt and lights Nunuba', function()
        local p = newWalk(limsa, 20, { cityQuest })
        accept(p)
        assert(progOf(p, questId) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.NUNUBA, bahamut.questIcon.MAP)
    end)

    it('stays in Limsa Lominsa when the briefing ask is declined', function()
        local p = atNunuba(0)
        talkTo(p, limsa, 'Nunuba'):expectDelegatedEvent('processEvent015')
        p:advanceEvent(0):expectSucceeded():expectNoDelegatedEvent('processEvent020')
        p:assertZone(limsa):assertPublicArea()
        assert(progOf(p, questId) == 0)
        p:assertPhase(questId, 0)
    end)

    it('briefs, moves to Prog 5 and enters the private tower', function()
        local p = enterDuty(0)
        p:assertPhase(questId, 5)
        assert(progOf(p, questId) == 5, 'the briefing moves the Prog to 5, got ' .. tostring(progOf(p, questId)))
        assert(p:findDirector(directorPath) ~= 0, 'the duty director should be the content area\'s own')
    end)

    it('spawns the first wave from the production rows', function()
        local p = enterDuty(0)
        local pins = bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA
        for n = 1, 6 do
            assertSpawned(p, contentActorId(tower, pins['TOWER_LEMMING_' .. n]), 'tower lemming ' .. n)
        end
    end)

    it('reopens the tower from the same talk after a lost duty', function()
        local p = enterDuty(5)
        p:assertPhase(questId, 5)
        assert(progOf(p, questId) == 5)
    end)

    it('returns to Nunuba at Prog 20 on the win signal', function()
        local p = enterDuty(0)
        winDuty(p)
        p:assertPhase(questId, 20)
        assert(progOf(p, questId) == 20, 'the win moves the Prog to 20, got ' .. tostring(progOf(p, questId)))
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
        p:assertZone(limsa):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.NUNUBA, bahamut.questIcon.MAP)
    end)

    -- A replacement brought back to the duty step must not take the old run's win.
    it('does not advance a run replaced while the duty waits', function()
        local p = enterDuty(0)
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)

        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 5)
        p:driveSignal(winSignal)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
        assert(progOf(p, questId) == 5, 'the replacement keeps Prog 5, got ' .. tostring(progOf(p, questId)))
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 0, 'the old run must not unbind')
    end)

    it('ignores a win signal raised outside the duty', function()
        local p = atNunuba(5)
        p:driveSignal(winSignal)
        p:assertPhase(questId, 5):assertZone(limsa):assertPublicArea()
        assert(progOf(p, questId) == 5)
    end)

    it('plays the two report scenes in one talk and moves to Prog 30', function()
        local p = atNunuba(20)
        talkTo(p, limsa, 'Nunuba'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 30)
        assert(progOf(p, questId) == 30, 'the report moves the Prog to 30, got ' .. tostring(progOf(p, questId)))
        p:assertQuestEnpc(questId, bahamut.enpcClass.NUNUBA, bahamut.questIcon.PLATE)
    end)

    -- The reward is paid on the first applied completion; native coverage checks the stored EXP.
    it('pays the reward at Nunuba and closes the quest', function()
        local p = atNunuba(30)
        talkTo(p, limsa, 'Nunuba'):expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
        assert(p.player:getCharVar(milestoneOf(questId, 'completion:event')) == 0,
            'completion clears the quest variables')
        talkTo(p, limsa, 'Nunuba'):expectNoDelegatedEvent('processEvent050')
    end)

    it('holds the reward while another class is active and pays once as a Marauder again', function()
        local p = atNunuba(30)

        chat(p, '!setjob fisher')
        talkOffClass(p, limsa, 'Nunuba', 'processEvent050')
        p:assertHasQuest(questId):assertPhase(questId, 30)
        assert(progOf(p, questId) == 30, 'an off-class talk keeps Prog 30, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob marauder')
        talkTo(p, limsa, 'Nunuba'):expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)

    it('walks the route from the offer to completion', function()
        local p = newWalk(limsa, 20, { cityQuest })
        accept(p)
        startDuty(p)
        p:assertZone(tower):assertPrivateArea(contentName, contentAreaType)
        winDuty(p)
        p:assertZone(limsa):assertPublicArea()
        assert(progOf(p, questId) == 20)

        talkTo(p, limsa, 'Nunuba'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(progOf(p, questId) == 30)

        talkTo(p, limsa, 'Nunuba'):expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)

    -- The run finds its owner through the live player and area handles, not the mocks.
    it('binds the duty for its owner on the first content tick', function()
        local p = enterDuty(0)
        p.player:completeZoneIn()
        p:tickContentUpdate():drain()
        assert(gameMessageCount(p, bahamut.gameMessage.BOUND_BY_DUTY) == 1, 'the owner in the duty hears the bind line')
    end)

    describe('content script', function()
        local tolls = bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA
        local firstWave =
        {
            tolls.TOWER_LEMMING_1,
            tolls.TOWER_LEMMING_2,
            tolls.TOWER_LEMMING_3,
            tolls.TOWER_LEMMING_4,
            tolls.TOWER_LEMMING_5,
            tolls.TOWER_LEMMING_6,
        }
        local secondWave = { tolls.TOWER_LEMMING_7, tolls.TOWER_LEMMING_8, tolls.LORD_OF_SWIFTPERCH_1 }
        local questActorId = bahamut.actorId.QUEST_MASK + questId

        local function load()
            return newContentWorld(contentPath, contentName)
        end

        local function killWave(w, spawnIds)
            for _, spawnId in ipairs(spawnIds) do
                w.kill(w.bySpawn(spawnId))
            end
        end

        -- Lands the first wave, lets a tick see it and clears it, then lands and sees the second.
        local function reachSecondWave(w)
            w.land()
            w.tick()
            killWave(w, firstWave)
            w.tick()
            w.land()
            w.tick()
        end

        it('spawns and rosters the first wave, then binds and engages', function()
            local w = load()
            assert(#w.rec.spawns == 6)
            for i = 1, 6 do
                assert(w.rec.spawns[i] == firstWave[i])
            end

            assert(#w.rec.members == 8 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#w.tagged('group') == 1)
            assert(#w.tagged('state') == 6 and w.tagged('state')[1].state == bahamut.actorState.ACTIVE)

            w.land()
            w.tick(2)
            local messages = w.tagged('msg')
            assert(#messages == 2 and messages[1].id == bahamut.gameMessage.BOUND_BY_DUTY and
                messages[2].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[2].param == bahamut.displayName.TOWER_LEMMING and messages[2].count == 6)
            assert(#w.tagged('engage') == 0, 'the lemmings hold before the engage delay')

            w.tick(5)
            local engages = w.tagged('engage')
            assert(#engages == 6 and engages[1].target == w.starterId)
            assert(#w.tagged('msg') == 2, 'the entry lines are sent once')
        end)

        it('brings in the second wave only after the first is down', function()
            local w = load()
            w.land()
            w.tick(2)
            killWave(w, { firstWave[1], firstWave[2], firstWave[3], firstWave[4], firstWave[5] })
            w.tick(3)
            assert(#w.rec.spawns == 6, 'one lemming still stands')
            killWave(w, { firstWave[6] })
            w.tick()
            assert(#w.rec.spawns == 9)
            for i = 1, 3 do
                assert(w.rec.spawns[6 + i] == secondWave[i])
            end

            w.tick(3)
            assert(#w.rec.spawns == 9, 'the second wave comes in once')
            assert(#w.rec.members == 11 and #w.tagged('state') == 9)
        end)

        it('engages the second wave on arrival', function()
            local w = load()
            reachSecondWave(w)
            -- The first wave died inside the engage delay, so only the second wave is sent.
            assert(#w.tagged('engage') == 3)
        end)

        it('raises the win after the settle delay and repeats it', function()
            local w = load()
            reachSecondWave(w)
            assert(#w.tagged('signal') == 0)
            killWave(w, secondWave)
            w.tick(2)
            assert(#w.tagged('signal') == 0, 'the win waits for the settle delay')
            w.tick()
            local signals = w.tagged('signal')
            assert(#signals == 1 and signals[1].name == winSignal)
            w.tick(5)
            assert(#w.tagged('signal') == 2, 'the win repeats until the waiter takes it')
            assert(#w.tagged('phase') == 0 and #w.tagged('finished') == 0,
                'the quest waiter owns the win teardown')

            -- A knockout after the win does not undo it, and the resend goes on.
            w.starter.dead = true
            w.tick(5)
            assert(#w.tagged('phase') == 0)
            assert(#w.tagged('signal') == 3)
        end)

        it('holds the win while the Lord of Swiftperch stands', function()
            local w = load()
            reachSecondWave(w)
            killWave(w, { secondWave[1], secondWave[2] })
            w.tick(10)
            assert(#w.tagged('signal') == 0)
        end)

        it('never reads an unapplied spawn as a win', function()
            local w = load()
            w.tick(5)
            assert(#w.tagged('signal') == 0)
        end)

        it('fails with an eject to Nunuba when a spawn never reaches the roster', function()
            local w = load()
            w.tick(12)
            expectFailure(w, questActorId, 5, true)
        end)

        it('fails without an eject when the player is knocked out', function()
            local w = load()
            w.land()
            w.tick(4)
            w.starter.dead = true
            w.tick(3)
            expectFailure(w, questActorId, 5, false)
        end)

        it('fails with an eject when the clock runs out', function()
            local w = load()
            w.land()
            w.tick(30 * 60 - 1)
            assert(#w.tagged('phase') == 0)
            w.tick(2)
            expectFailure(w, questActorId, 5, true)
            local eject = w.tagged('eject')[1]
            assert(eject.zoneId == limsa, 'zone ' .. tostring(eject.zoneId))
            assert(eject.x == -753.440 and eject.z == 398.010, 'pos ' .. tostring(eject.x) .. ',' .. tostring(eject.z))
        end)

        it('fails with an eject once on abort', function()
            local w = load()
            w.land()
            w.tick()
            w.content.onAbort(w.starter, w.area, w.director)
            w.content.onAbort(w.starter, w.area, w.director)
            expectFailure(w, questActorId, 5, true)
        end)

        it('finishes without touching an owner who returned out', function()
            local w = load()
            w.land()
            w.tick(4)
            w.starter.privateArea = nil
            w.tick(3)
            expectSilentFinish(w, 1)

            local aborted = load()
            aborted.land()
            aborted.tick()
            aborted.starter.privateArea = nil
            aborted.content.onAbort(aborted.starter, aborted.area, aborted.director)
            expectSilentFinish(aborted, 1)
        end)

        it('releases a replaced run without touching the new quest', function()
            local w = load()
            w.land()
            w.tick(4)
            w.quest.valid = false
            w.tick(2)
            expectReleased(w)
        end)

        it('leaves the session state alone when an older area aborts under a newer one', function()
            local w = load()
            w.land()
            w.tick(2)
            local older = w.area
            w.open(2)
            w.content.onAbort(w.starter, older, w.director)
            assert(#w.tagged('finished') == 0 and #w.tagged('phase') == 0 and #w.tagged('eject') == 0)
        end)

        it('keeps a run per area when an old attempt is still open', function()
            local w = load()
            w.land()
            w.tick(4)
            -- Return, then Nunuba opens a second attempt before the first area ticks again.
            w.starter.privateArea = nil
            local second = w.open(2)
            w.land(second)

            w.tick(5)
            assert(#w.tagged('finished') == 0, 'the old area holds while the owner is in the newer attempt')
            assert(#w.tagged('msg', 2) == 0, 'the old area leaves the new one alone')

            w.tick(5, second)
            assert(#w.tagged('msg', 2) == 2, 'the newer area binds its own run')
        end)
    end)
end)
