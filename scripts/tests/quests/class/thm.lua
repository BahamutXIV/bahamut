-----------------------------------
-- Spec: Thaumaturge class quests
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
dofile('scripts/enum/modifier.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/globals/interaction/quest_items.lua')

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

local THAUMATURGE = 22
local cityQuest = bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET

local function newWalk(zoneId, level, completed, quests)
    return bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = THAUMATURGE,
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
        mob.clearEnmity = function()
            rec.ops[#rec.ops + 1] = { tag = 'calm', actor = mob.actorId, step = 'enmity' }
        end
        mob.setAttackable = function(_, attackable)
            rec.ops[#rec.ops + 1] = { tag = 'calm', actor = mob.actorId, step = 'attackable', value = attackable }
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
            Quest = options.Quest or (options.recordFlags and
                {
                    getByQuestId = function()
                        if options.noDefinition then
                            return nil
                        end

                        return { setFlag = function(_, _, name, value) rec.flags[name] = value end }
                    end,
                }) or Quest,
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
                        has = function(player, itemId)
                            assert(player == rec.starter, 'key items are read on the starter handle')
                            return rec.keyItems[itemId] == true
                        end,
                        giveKeyItem = function(player, itemId)
                            assert(player == rec.starter, 'key items are given on the starter handle')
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
    starter.currentParty =
    {
        addMember = function(_, actorId)
            rec.ops[#rec.ops + 1] = { tag = 'party', actor = actorId }
        end,
    }
    starter.isDead = function(self) return self.dead end
    starter.getPrivateArea = function(self) return self.privateArea end
    rec.starter = starter
    -- The area roster hands out a restricted handle, not the starter itself.
    local rosterHandle = setmetatable({ actorId = starterId },
        { __index = function(_, key) if key == 'dead' then return starter.dead end end })
    local director = {}
    director.addMember = function(_, member)
        rec.members[#rec.members + 1] = member
    end
    director.startContentGroup = function()
        rec.ops[#rec.ops + 1] = { tag = 'group' }
    end

    local function open(contentAreaId)
        local area = { contentAreaId = contentAreaId, runId = contentAreaId, players = { rosterHandle }, mobs = {}, allies = {} }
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
        for _, roster in ipairs({ area.mobs, area.allies }) do
            for index, entry in ipairs(roster) do
                if entry == mob then
                    table.remove(roster, index)
                    break
                end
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

describe('The Big Payback walkthrough', function()
    local questId = bahamut.quest.class.thaumaturge.THE_BIG_PAYBACK
    local questPath = 'scripts/quests/class/thm/01_The_Big_Payback.lua'
    local contentPath = 'scripts/instances/quests/Western_Thanalan/The_Big_Payback.lua'
    local contentName = 'SimpleContentThm20001'
    local winSignal = 'thm200GoatsDefeated'

    local function accept(p)
        talkTo(p, bahamut.zone.ULDAH_209, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
    end

    local function atDuty()
        local p = newWalk(bahamut.zone.WESTERN_THANALAN, 20, {}, { { id = questId, phase = 5 } })
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 5)
        return p
    end

    it('declares the rewards, phases, duty and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 1760 and reward.gil == 20000)
        assert(#reward.items == 1 and reward.items[1].itemId == bahamut.item.WIND_BRAND)
        assert(quest.rewards['illofii:briefed'].npcLinkshells[1] == bahamut.npcLinkshell.ARRZANETH_OSSUARY)
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.ILLOFII)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.theBigPayback.ILLOFII)
        assert(quest.phases[5].enpcs[1].enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER)
        assert(quest.phases[5].enpcs[1].push == true and quest.phases[5].enpcs[1].icon == bahamut.questIcon.HIDE)
        assert(quest.phases[5].markers[1] == bahamut.journalMarker.theBigPayback.OBJECTIVE)
        assert(quest.phases[20].enpcs[1].icon == bahamut.questIcon.PLATE)
        assert(quest.phases[20].markers[1] == bahamut.journalMarker.theBigPayback.ILLOFII2)
        assert(quest.offers[1][bahamut.zone.ULDAH_209].Yayake.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        local area = quest.contentAreas.duty
        assert(area.content == contentName and area.actor == 'Thm20001' and
            area.contentZoneId == bahamut.zone.WESTERN_THANALAN)
        assert(bahamut.instance.lookup[contentName] == 'Western_Thanalan/The_Big_Payback')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer without a city-state story quest', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20)
        talkTo(p, bahamut.zone.ULDAH_209, 'Yayake'):expectNoDelegatedEvent('processEventYayakeStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 20', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 19, { cityQuest })
        talkTo(p, bahamut.zone.ULDAH_209, 'Yayake'):expectNoDelegatedEvent('processEventYayakeStart')
        p:assertNoQuest(questId)
    end)

    for _, story in ipairs({ bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS, bahamut.quest.mainScenario.CALAMITY_COMETH }) do
        it('offers after story quest ' .. story, function()
            local p = newWalk(bahamut.zone.ULDAH_209, 20, { story })
            talkTo(p, bahamut.zone.ULDAH_209, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        end)
    end

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { cityQuest })
        talkTo(p, bahamut.zone.ULDAH_209, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('accepts at Yayake and lights I\'llofii', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { cityQuest })
        accept(p)
        assert(progOf(p, questId) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.ILLOFII, bahamut.questIcon.MAP)
    end)

    it('ignores a win signal raised outside the duty', function()
        local p = atDuty()
        p:driveSignal(winSignal)
        p:assertPhase(questId, 5):assertZone(bahamut.zone.WESTERN_THANALAN):assertPublicArea()
        assert(progOf(p, questId) == 5)
    end)

    -- The reward is paid on the first applied completion; native coverage checks the stored EXP.
    it('pays the reward at I\'llofii and closes the quest', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, {}, { { id = questId, phase = 20 } })
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 20)
        p:assertQuestEnpc(questId, bahamut.enpcClass.ILLOFII, bahamut.questIcon.PLATE)
        talkTo(p, bahamut.zone.ULDAH_209, 'Illofii'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
        assert(p.player:getCharVar(milestoneOf(questId, 'completion:event')) == 0,
            'completion clears the quest variables')
        talkTo(p, bahamut.zone.ULDAH_209, 'Illofii'):expectNoDelegatedEvent('processEvent030')
    end)

    it('holds the reward while another class is active and pays once as a Thaumaturge again', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, {}, { { id = questId, phase = 20 } })
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 20)

        chat(p, '!setjob fisher')
        talkOffClass(p, bahamut.zone.ULDAH_209, 'Illofii', 'processEvent030')
        p:assertHasQuest(questId):assertPhase(questId, 20)
        assert(progOf(p, questId) == 20, 'an off-class talk keeps Prog 20, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob thaumaturge')
        talkTo(p, bahamut.zone.ULDAH_209, 'Illofii'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)

    it('opens Revelry in Rivalry only after this quest', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 30, { cityQuest })
        talkTo(p, bahamut.zone.ULDAH_209, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(0):expectSucceeded():expectEnd()
        p:assertNoQuest(bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY)
    end)

    describe('content script', function()
        local nannygoat = bahamut.battleNpcSpawn.WESTERN_THANALAN
        local nannyIds =
        {
            nannygoat.NANNYGOAT_1,
            nannygoat.NANNYGOAT_2,
            nannygoat.NANNYGOAT_3,
            nannygoat.NANNYGOAT_4,
            nannygoat.NANNYGOAT_5,
        }
        local questActorId = bahamut.actorId.QUEST_MASK + questId

        local function load(options)
            return newContentWorld(contentPath, contentName, options)
        end

        local function killNannies(w, count)
            for i = 1, count do
                w.kill(w.bySpawn(nannyIds[i]))
            end
        end

        it('spawns and rosters the herd, then binds and engages', function()
            local w = load()
            assert(#w.rec.spawns == 5)
            for i = 1, 5 do
                assert(w.rec.spawns[i] == nannyIds[i])
            end

            assert(#w.rec.members == 7 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#w.tagged('group') == 1)
            assert(#w.tagged('state') == 5 and w.tagged('state')[1].state == bahamut.actorState.ACTIVE)

            w.land()
            w.tick(2)
            local messages = w.tagged('msg')
            assert(#messages == 2 and messages[1].id == bahamut.gameMessage.BOUND_BY_DUTY and
                messages[2].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[2].param == bahamut.displayName.NANNYGOAT and messages[2].count == 5)
            assert(#w.tagged('engage') == 0, 'the herd holds before the engage delay')

            w.tick(5)
            local engages = w.tagged('engage')
            assert(#engages == 5 and engages[1].target == w.starterId)
            assert(#w.tagged('msg') == 2, 'the entry lines are sent once')
        end)

        it('brings the billygoat in at the last nannygoat and not before', function()
            local w = load()
            w.tick(2)
            assert(#w.rec.spawns == 5, 'nothing joins before the herd has arrived')
            w.land()
            w.tick()
            killNannies(w, 3)
            w.tick(3)
            assert(#w.rec.spawns == 5, 'two nannygoats are still standing')
            killNannies(w, 4)
            w.tick()
            assert(#w.rec.spawns == 6 and w.rec.spawns[6] == nannygoat.DEATH_MARKED_BILLYGOAT_1)
            w.tick(3)
            assert(#w.rec.spawns == 6, 'the billygoat joins once')
            assert(w.rec.members[#w.rec.members] == w.bySpawn(nannygoat.DEATH_MARKED_BILLYGOAT_1))
        end)

        it('hands out the horn at the billygoat and sends the enraged nannygoat last', function()
            local w = load()
            w.land()
            w.tick()
            killNannies(w, 4)
            w.tick(3)
            w.land()
            w.tick(2)
            assert(#w.rec.spawns == 6)
            assert(not w.rec.keyItems[bahamut.item.TWISTED_ALDGOAT_HORN], 'the horn waits for the billygoat')

            killNannies(w, 5)
            w.tick(2)
            assert(#w.rec.spawns == 6, 'the billygoat still stands')
            w.kill(w.bySpawn(nannygoat.DEATH_MARKED_BILLYGOAT_1))
            w.tick()
            assert(w.rec.keyItems[bahamut.item.TWISTED_ALDGOAT_HORN] == true)
            assert(#w.rec.spawns == 7 and w.rec.spawns[7] == nannygoat.ENRAGED_NANNYGOAT_1)
            w.tick(3)
            assert(#w.tagged('item') == 1, 'the horn is handed out once')
            assert(#w.tagged('signal') == 0, 'the enraged nannygoat has not fallen')
        end)

        -- Walks the herd and the billygoat down; the enraged nannygoat is standing and seen.
        local function reachEnraged(w)
            w.land()
            w.tick()
            killNannies(w, 5)
            w.tick()
            w.land()
            w.tick()
            w.kill(w.bySpawn(nannygoat.DEATH_MARKED_BILLYGOAT_1))
            w.tick()
            w.land()
            w.tick()
        end

        it('raises the win after the settle delay and repeats it', function()
            local w = load()
            reachEnraged(w)
            assert(#w.tagged('signal') == 0)
            w.kill(w.bySpawn(nannygoat.ENRAGED_NANNYGOAT_1))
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

        it('holds the win while the horn cannot be handed out', function()
            local w = load({ itemRefused = true })
            reachEnraged(w)
            w.kill(w.bySpawn(nannygoat.ENRAGED_NANNYGOAT_1))
            w.tick(10)
            assert(#w.tagged('signal') == 0, 'the win waits for the horn')
        end)

        it('never reads an unapplied spawn as a win', function()
            local w = load()
            w.tick(5)
            assert(#w.tagged('signal') == 0)
        end)

        it('fails with an eject when a spawn never reaches the roster', function()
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
            assert(eject.x == -1229.530 and eject.z == -298.290, 'the eject stands past the trigger circle')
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
            -- Return, then the trigger opens a second attempt before the first area ticks again.
            w.starter.privateArea = nil
            local second = w.open(2)
            w.land(second)

            w.tick(5)
            assert(#w.tagged('finished') == 0, 'the old area holds while the owner is in the newer attempt')
            assert(#w.tagged('msg', 2) == 0, 'the old area leaves the new one alone')

            w.tick(5, second)
            assert(#w.tagged('engage') >= 5)
        end)
    end)
end)

describe('Revelry in Rivalry walkthrough', function()
    local questId = bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY
    local questPath = 'scripts/quests/class/thm/02_Revelry_in_Rivalry.lua'
    local contentPath = 'scripts/instances/quests/Lower_La_Noscea/Revelry_in_Rivalry.lua'
    local contentName = 'SimpleContentThm30001'
    local winSignal = 'thm300IgnisDefeated'
    local prerequisite = { bahamut.quest.class.thaumaturge.THE_BIG_PAYBACK }
    local uldah = bahamut.zone.ULDAH_209
    local guild = bahamut.zone.LIMSA_LOMINSA_230
    local noscea = bahamut.zone.LOWER_LA_NOSCEA

    local function start(zoneId, prog, level)
        local p = newWalk(zoneId, level or 30, prerequisite, { { id = questId, phase = prog } })
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
        return p
    end

    it('declares the rewards, phases, flag, duty and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 3420 and reward.gil == 30000 and reward.items == nil)
        assert(quest.flags.SmithSurvived ~= nil)
        local markers = bahamut.journalMarker.revelryInRivalry
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.OVERWEENING_THAUMATURGE)
        assert(quest.phases[0].markers[1] == markers.OVERWEENING_THAUMATURGE)
        assert(quest.phases[5].enpcs[1].enpc == bahamut.enpcClass.BADERON)
        assert(quest.phases[5].markers[1] == markers.BADERON)
        local smithTrigger = quest.phases[10].enpcs[1]
        assert(smithTrigger.enpc == bahamut.enpcClass.BIZARRE_BLACKSMITH and smithTrigger.push == true and
            smithTrigger.icon == bahamut.questIcon.HIDE)
        assert(quest.phases[10].markers[1] == markers.OBJECTIVE)
        assert(quest.phases[20].markers[1].marker == markers.BODENOLF and
            quest.phases[20].markers[2].marker == markers.BODENOLF2)
        assert(quest.phases[21].markers[1] == markers.BODENOLF3)
        assert(quest.phases[22].markers[1] == markers.YAYAKE)
        assert(quest.phases[23].markers[1] == markers.OVERWEENING_THAUMATURGE2)
        assert(quest.phases[30].enpcs[1].icon == bahamut.questIcon.PLATE and quest.phases[30].markers[1] == markers.YAYAKE2)
        assert(quest.offers[1][uldah].Yayake.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        local area = quest.contentAreas.duty
        assert(area.content == contentName and area.actor == 'Thm30001' and area.contentZoneId == noscea)
        assert(bahamut.instance.lookup[contentName] == 'Lower_La_Noscea/Revelry_in_Rivalry')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer before The Big Payback', function()
        local p = newWalk(uldah, 30, { cityQuest })
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(0):expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 30', function()
        local p = newWalk(uldah, 29, prerequisite)
        talkTo(p, uldah, 'Yayake'):expectNoDelegatedEvent('processEventYayakeStart')
        p:assertNoQuest(questId)
    end)

    it('offers after The Big Payback at level 30 and honors a decline', function()
        local p = newWalk(uldah, 30, prerequisite)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('accepts at Yayake and lights the rival', function()
        local p = newWalk(uldah, 30, prerequisite)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p, questId) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OVERWEENING_THAUMATURGE, bahamut.questIcon.MAP)
    end)

    it('tells Bodenolf the smith was lost', function()
        local p = start(guild, 20)
        talkTo(p, guild, 'Bodenolf'):expectDelegatedEvent('processEvent027')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 21)
        assert(progOf(p, questId) == 21)
    end)

    it('tells Bodenolf the smith survived', function()
        local p = start(guild, 20)
        p.player:seedCharVar('Quest[' .. questId .. ']SmithSurvived', 1)
        talkTo(p, guild, 'Bodenolf'):expectDelegatedEvent('processEvent028')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 21)
        assert(progOf(p, questId) == 21)
    end)

    it('moves on from the Echo only on a yes', function()
        local p = start(guild, 21)
        talkTo(p, guild, 'Bodenolf'):expectDelegatedEvent('processEvent030')
        p:advanceEvent(0):expectSucceeded():expectEnd()
        assert(progOf(p, questId) == 21, 'a refused Echo repeats the step')

        talkTo(p, guild, 'Bodenolf'):expectDelegatedEvent('processEvent030')
        p:advanceEvent(1):expectSucceeded():expectEnd()
        p:assertPhase(questId, 22)
        assert(progOf(p, questId) == 22)
        p:assertQuestEnpc(questId, bahamut.enpcClass.YAYAKE, bahamut.questIcon.MAP)
    end)

    -- The reward is paid on the first applied completion; native coverage checks the stored EXP.
    it('pays the reward at Yayake and closes the quest', function()
        local p = start(uldah, 30)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
        assert(p.player:getCharVar(milestoneOf(questId, 'completion:event')) == 0,
            'completion clears the quest variables')
        talkTo(p, uldah, 'Yayake'):expectNoDelegatedEvent('processEvent050')
    end)

    describe('content script', function()
        local pins = bahamut.battleNpcSpawn.LOWER_LA_NOSCEA
        local smithPin = pins.BIZARRE_BLACKSMITH_1
        local ignisPin = pins.IGNIS_FATUUS_1
        local questActorId = bahamut.actorId.QUEST_MASK + questId

        local function load(options)
            options = options or {}
            options.allySpawns = { [smithPin] = true }
            options.recordFlags = true
            return newContentWorld(contentPath, contentName, options)
        end

        local function itemOps(w)
            return w.tagged('item')
        end

        it('spawns the smith and the wisp, joins the smith to the party and clears the verdict', function()
            local w = load()
            assert(#w.rec.spawns == 2 and w.rec.spawns[1] == smithPin and w.rec.spawns[2] == ignisPin)
            assert(#w.rec.members == 4 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#w.tagged('party') == 1 and w.tagged('party')[1].actor == w.bySpawn(smithPin).actorId)
            assert(#w.tagged('group') == 1)
            assert(w.rec.flags.SmithSurvived == false)
        end)

        it('says the entry lines once and sets the wisp on the smith', function()
            local w = load()
            w.land()
            w.tick(2)
            local messages = w.tagged('msg')
            assert(#messages == 2 and messages[1].id == bahamut.gameMessage.BOUND_BY_DUTY and
                messages[2].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[2].param == bahamut.displayName.IGNIS_FATUUS and messages[2].count == 1)
            assert(#w.tagged('engage') == 0, 'the wisp holds before the engage delay')

            w.tick(5)
            local engages = w.tagged('engage')
            assert(#engages == 2)
            assert(engages[1].actor == w.bySpawn(ignisPin).actorId and engages[1].target == w.bySpawn(smithPin).actorId)
            assert(engages[2].actor == w.bySpawn(smithPin).actorId and engages[2].target == w.bySpawn(ignisPin).actorId)
            assert(#w.tagged('msg') == 2)
        end)

        it('wins with the smith alive, recording the verdict and the writ', function()
            local w = load()
            w.land()
            w.tick(4)
            w.kill(w.bySpawn(ignisPin))
            w.tick(2)
            assert(w.rec.flags.SmithSurvived == true)
            assert(#itemOps(w) == 1 and itemOps(w)[1].itemId == bahamut.item.WRIT_OF_ACCESS)
            assert(#w.tagged('signal') == 0, 'the win waits for the settle delay')
            w.tick()
            local signals = w.tagged('signal')
            assert(#signals == 1 and signals[1].name == winSignal)
            w.tick(5)
            assert(#w.tagged('signal') == 2, 'the win repeats until the waiter takes it')
            assert(#itemOps(w) == 1, 'the writ is paid once')
            assert(#w.tagged('phase') == 0 and #w.tagged('finished') == 0)

            -- A knockout after the win does not undo it, and the resend goes on.
            w.starter.dead = true
            w.tick(5)
            assert(#w.tagged('phase') == 0 and #w.tagged('signal') == 3)
        end)

        it('wins with the smith lost, turning the wisp on the player', function()
            local w = load()
            w.land()
            w.tick(4)
            assert(#w.tagged('engage') == 2)
            w.kill(w.bySpawn(smithPin))
            w.tick()
            local engages = w.tagged('engage')
            assert(#engages == 3 and engages[3].actor == w.bySpawn(ignisPin).actorId and engages[3].target == w.starterId)
            w.tick(3)
            assert(#w.tagged('engage') == 3, 'the wisp is turned once')

            w.kill(w.bySpawn(ignisPin))
            w.tick(4)
            assert(w.rec.flags.SmithSurvived == false)
            assert(#w.tagged('signal') == 1 and #itemOps(w) == 1)
        end)

        it('holds the win until the writ is granted', function()
            local options = { itemRefused = true }
            local w = load(options)
            w.land()
            w.tick(4)
            w.kill(w.bySpawn(ignisPin))
            w.tick(10)
            assert(#w.tagged('signal') == 0 and #itemOps(w) == 0)
            assert(#w.tagged('phase') == 0)

            options.itemRefused = false
            w.tick(4)
            assert(#itemOps(w) == 1 and #w.tagged('signal') == 1)
        end)

        it('does not pay or record for a replaced run', function()
            local w = load()
            w.land()
            w.tick(4)
            w.kill(w.bySpawn(ignisPin))
            w.quest.valid = false
            w.tick(3)
            expectReleased(w)
            assert(w.rec.flags.SmithSurvived == false)
        end)

        it('keeps the win back while the quest definition is unavailable', function()
            local options = { noDefinition = true }
            local w = load(options)
            w.land()
            w.tick(4)
            w.kill(w.bySpawn(ignisPin))
            w.tick(6)
            assert(#w.tagged('signal') == 0 and #itemOps(w) == 0 and w.rec.flags.SmithSurvived == nil)

            options.noDefinition = false
            w.tick(4)
            assert(w.rec.flags.SmithSurvived == true and #itemOps(w) == 1 and #w.tagged('signal') == 1)
        end)

        it('never reads an unapplied spawn as a win', function()
            local w = load()
            w.tick(5)
            assert(#w.tagged('signal') == 0)
        end)

        it('fails with an eject when the smith never reaches the roster', function()
            local w = load()
            w.bySpawn(smithPin).landed = true
            w.land()
            w.tick(12)
            expectFailure(w, questActorId, 10, true)
        end)

        it('fails with an eject when nothing reaches the roster', function()
            local w = load()
            w.tick(12)
            expectFailure(w, questActorId, 10, true)
        end)

        it('fails without an eject when the player is knocked out', function()
            local w = load()
            w.land()
            w.tick(4)
            w.starter.dead = true
            w.tick(3)
            expectFailure(w, questActorId, 10, false)
        end)

        it('fails with an eject when the clock runs out', function()
            local w = load()
            w.land()
            w.tick(30 * 60 - 1)
            assert(#w.tagged('phase') == 0)
            w.tick(2)
            expectFailure(w, questActorId, 10, true)
            local eject = w.tagged('eject')[1]
            assert(eject.x == -494.716 and eject.z == -373.102, 'the eject stands past the trigger circle')
        end)

        it('fails with an eject once on abort', function()
            local w = load()
            w.land()
            w.tick()
            w.content.onAbort(w.starter, w.area, w.director)
            w.content.onAbort(w.starter, w.area, w.director)
            expectFailure(w, questActorId, 10, true)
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

describe('Law and the Order walkthrough', function()
    local questId = bahamut.quest.class.thaumaturge.LAW_AND_THE_ORDER
    local questPath = 'scripts/quests/class/thm/03_Law_and_the_Order.lua'
    local contentPath = 'scripts/instances/quests/Western_Thanalan/Law_and_the_Order.lua'
    local contentName = 'SimpleContentThm30601'
    local winSignal = 'thm306RivalYielded'
    local prerequisite = { bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY }
    local uldah = bahamut.zone.ULDAH_209
    local wreck = bahamut.zone.WESTERN_THANALAN

    local function start(zoneId, prog, level)
        local p = newWalk(zoneId, level or 36, prerequisite, { { id = questId, phase = prog } })
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
        return p
    end

    it('declares the rewards, phases, duel and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 4720 and reward.gil == 36000 and reward.items == nil)
        local markers = bahamut.journalMarker.lawAndTheOrder
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.ILLOFII and quest.phases[0].markers[1] == markers.ILLOFII)
        assert(quest.phases[5].enpcs[1].enpc == bahamut.enpcClass.OVERWEENING_THAUMATURGE)
        assert(quest.phases[5].markers[1] == markers.OVERWEENING_THAUMATURGE)
        assert(quest.phases[10].markers[1] == markers.OVERWEENING_THAUMATURGE2)
        assert(quest.phases[20].enpcs[1].icon == bahamut.questIcon.PLATE and quest.phases[20].markers[1] == markers.ILLOFII2)
        assert(quest.offers[1][uldah].Yayake.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        local area = quest.contentAreas.duel
        assert(area.content == contentName and area.actor == 'Thm30601' and area.contentZoneId == wreck)
        assert(bahamut.instance.lookup[contentName] == 'Western_Thanalan/Law_and_the_Order')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer before Revelry in Rivalry', function()
        local p = newWalk(uldah, 36, { cityQuest })
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(0):expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 36', function()
        local p = newWalk(uldah, 35, prerequisite)
        talkTo(p, uldah, 'Yayake'):expectNoDelegatedEvent('processEventYayakeStart')
        p:assertNoQuest(questId)
    end)

    it('offers after Revelry in Rivalry at level 36 and honors a decline', function()
        local p = newWalk(uldah, 36, prerequisite)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('accepts at Yayake and lights I\'llofii', function()
        local p = newWalk(uldah, 36, prerequisite)
        talkTo(p, uldah, 'Yayake'):expectDelegatedEvent('processEventYayakeStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.ILLOFII, bahamut.questIcon.MAP)
    end)

    it('pays the reward at I\'llofii and closes the quest', function()
        local p = start(uldah, 20)
        talkTo(p, uldah, 'Illofii'):expectDelegatedEvent('processEvent060')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
        assert(p.player:getCharVar(milestoneOf(questId, 'completion:event')) == 0,
            'completion clears the quest variables')
        talkTo(p, uldah, 'Illofii'):expectNoDelegatedEvent('processEvent060')
    end)

    describe('content script', function()
        local rivalPin = bahamut.battleNpcSpawn.WESTERN_THANALAN.OVERWEENING_THAUMATURGE_1
        local questActorId = bahamut.actorId.QUEST_MASK + questId
        -- The lock is a switch that stops a fatal blow at 1 HP.
        local floorHp = 1

        local function load()
            return newContentWorld(contentPath, contentName)
        end

        it('spawns the rival under the minimum health lock', function()
            local w = load()
            assert(#w.rec.spawns == 1 and w.rec.spawns[1] == rivalPin)
            assert(#w.rec.members == 3 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#w.tagged('group') == 1)
            local locks = w.tagged('mod')
            assert(#locks == 1 and locks[1].modifier == bahamut.modifier.MINIMUM_HP_LOCK and locks[1].value == floorHp)
        end)

        it('says the entry lines once and sets the rival on the player', function()
            local w = load()
            w.land()
            w.tick(2)
            local messages = w.tagged('msg')
            assert(#messages == 2 and messages[1].id == bahamut.gameMessage.BOUND_BY_DUTY and
                messages[2].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[2].param == bahamut.displayName.OVERWEENING_THAUMATURGE and messages[2].count == 1)
            assert(#w.tagged('engage') == 0, 'the rival holds before the engage delay')

            w.tick(5)
            local engages = w.tagged('engage')
            assert(#engages == 1 and engages[1].target == w.starterId)
        end)

        it('raises the win once the rival is at its floor', function()
            local w = load()
            w.land()
            w.tick(4)
            w.bySpawn(rivalPin).hp = floorHp + 1
            w.tick(5)
            assert(#w.tagged('signal') == 0, 'above the floor the duel goes on')

            w.bySpawn(rivalPin).hp = floorHp
            w.tick(2)
            local calm = w.tagged('calm')
            assert(#calm == 2 and calm[1].step == 'enmity' and calm[2].step == 'attackable' and calm[2].value == false and
                calm[2].actor == w.bySpawn(rivalPin).actorId, 'the yielded rival stops fighting once')
            assert(#w.tagged('signal') == 0, 'the win waits for the settle delay')
            w.tick()
            local signals = w.tagged('signal')
            assert(#signals == 1 and signals[1].name == winSignal)
            w.tick(5)
            assert(#w.tagged('signal') == 2, 'the win repeats until the waiter takes it')
            assert(#w.tagged('phase') == 0 and #w.tagged('finished') == 0)
        end)

        it('keeps the yield through a knockout that follows it', function()
            local w = load()
            w.land()
            w.tick(4)
            w.bySpawn(rivalPin).hp = floorHp
            w.tick()
            w.starter.dead = true
            w.tick(5)
            assert(#w.tagged('phase') == 0 and #w.tagged('signal') >= 1)
        end)

        it('does not read an uninitialized zero health as a yield', function()
            local w = load()
            w.land()
            w.bySpawn(rivalPin).hp = 0
            w.tick(8)
            assert(#w.tagged('signal') == 0)
        end)

        it('reads a rival that left the roster after being seen as a yield', function()
            local w = load()
            w.land()
            w.tick(4)
            w.kill(w.bySpawn(rivalPin))
            w.tick(3)
            assert(#w.tagged('signal') == 1)
        end)

        it('never reads an unapplied spawn as a win', function()
            local w = load()
            w.tick(5)
            assert(#w.tagged('signal') == 0)
        end)

        it('fails with an eject when the rival never reaches the roster', function()
            local w = load()
            w.tick(12)
            expectFailure(w, questActorId, 10, true)
        end)

        it('fails without an eject when the player is knocked out', function()
            local w = load()
            w.land()
            w.tick(4)
            w.starter.dead = true
            w.tick(3)
            expectFailure(w, questActorId, 10, false)
        end)

        it('fails with an eject when the clock runs out', function()
            local w = load()
            w.land()
            w.tick(30 * 60 - 1)
            assert(#w.tagged('phase') == 0)
            w.tick(2)
            expectFailure(w, questActorId, 10, true)
        end)

        it('fails with an eject once on abort', function()
            local w = load()
            w.land()
            w.tick()
            w.content.onAbort(w.starter, w.area, w.director)
            w.content.onAbort(w.starter, w.area, w.director)
            expectFailure(w, questActorId, 10, true)
        end)

        it('finishes without touching an owner who returned out', function()
            local w = load()
            w.land()
            w.tick(4)
            w.starter.privateArea = nil
            w.tick(3)
            expectSilentFinish(w, 1)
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

-- The abandon and completion hooks take back exactly the quest's key items.
local function describeKeyItemCleanup(name, questPath, itemIds)
    describe(name .. ' key items', function()
        for _, hook in ipairs({ 'onAbandonQuest', 'onCompleteQuest' }) do
            it(hook .. ' takes back the quest key items and nothing else', function()
                local quest = bahamut.test.msq.loadFixtureScript(questPath)
                local unrelated = bahamut.item.TAYLORS_LETTER
                local held = { [unrelated] = true }
                for _, itemId in ipairs(itemIds) do
                    held[itemId] = true
                end

                local removed = {}
                local keyItems =
                {
                    hasItem = function(_, itemId) return held[itemId] == true end,
                    removeItem = function(_, itemId, quantity)
                        assert(held[itemId] and quantity == 1, 'only a held item is removed, once')
                        held[itemId] = nil
                        removed[#removed + 1] = itemId
                    end,
                }
                local player =
                {
                    getItemPackage = function(_, location)
                        assert(location == bahamut.inventoryLocation.KEYITEMS, 'key items live in the key item package')
                        return keyItems
                    end,
                    getCharVar = function() return 0 end,
                    setCharVar = function() end,
                }
                quest[hook](player)
                assert(#removed == #itemIds, 'every quest key item is removed once')
                for _, itemId in ipairs(itemIds) do
                    assert(held[itemId] == nil, 'item ' .. itemId .. ' is taken back')
                end

                assert(held[unrelated] == true, 'an unrelated key item stays')
                quest[hook](player)
                assert(#removed == #itemIds, 'a repeat call removes nothing more')
            end)
        end
    end)
end

describeKeyItemCleanup('The Big Payback', 'scripts/quests/class/thm/01_The_Big_Payback.lua',
    { bahamut.item.TWISTED_ALDGOAT_HORN })

describeKeyItemCleanup('Revelry in Rivalry', 'scripts/quests/class/thm/02_Revelry_in_Rivalry.lua',
    { bahamut.item.WRIT_OF_ACCESS })
