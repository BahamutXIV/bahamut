-----------------------------------
-- Spec: Conjurer class quests
-----------------------------------

-- A --file filter that names only this spec skips the framework files.
if not (bahamut and bahamut.test and bahamut.test.walkthrough) then
    dofile('scripts/tests/helpers/walkthrough.lua')
end

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/data/instance_routes.lua')

local CONJURER = 23
local storyQuest = bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS
-- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
local questCompleteText = 25086

local function newWalk(zoneId, level, quests, completed)
    return bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = CONJURER,
            level = level,
            quests = quests or {},
            completed = completed or {},
            gmLevel = 3,
        })
end

-- A walk already holding the quest at the given Prog, with the journal phase equal to it.
local function walkAt(zoneId, level, questId, prog, completed)
    local p = newWalk(zoneId, level, { { id = questId, phase = prog } }, completed)
    p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
    return p
end

local function actorIn(p, zoneId, uniqueId)
    local actorId = p.app:scriptActorId(zoneId, uniqueId)
    assert(actorId ~= 0, uniqueId .. ' should resolve from the production spawn rows')
    return actorId
end

local function talkTo(p, zoneId, uniqueId)
    return p:trigger(actorIn(p, zoneId, uniqueId), 'talkDefault', 'talk'):expectSucceeded()
end

local function progOf(p, questId)
    return p.player:getCharVar('Quest[' .. questId .. ']Prog')
end

local function assertStep(p, questId, prog)
    p:assertPhase(questId, prog)
    assert(progOf(p, questId) == prog, 'the step holds Prog ' .. prog .. ', got ' .. tostring(progOf(p, questId)))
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

-- One talk that plays its scene and moves the quest to the next step.
local function stepTalk(p, zoneId, uniqueId, questId, eventName, toProg)
    talkTo(p, zoneId, uniqueId):expectDelegatedEvent(eventName)
    p:advanceEvent():expectSucceeded()
    assertStep(p, questId, toProg)
end

-- A content mob's actor id in the first instance slot: content member 0x40000 + spawn id % 1000.
local function contentMobActorId(zoneId, spawnId)
    return 1073741824 + (zoneId * 524288) + 0x40000 + (spawnId % 1000)
end

local function assertZoneInSpawn(p, actorId, name)
    local spawned = false
    for index = 1, #p.last.zoneInClientSends do
        local packet = p.last.zoneInClientSends[index]
        spawned = spawned or (packet.opcode == 0x00CA and packet.sourceId == actorId)
    end

    assert(spawned, 'the zone-in must spawn ' .. name .. ' with 0x00CA')
end

-- Drives a duty's win: the notice opens, the win signal resumes it, and the
-- aftermath scene closes the run back in the public world.
local function winDuty(p, directorPath, winSignal, aftermath)
    local directorId = p:findDirector(directorPath)
    assert(directorId ~= 0, 'the duty director should be the content area\'s own')
    p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
    p.last = p.player:updateEvent(directorId, 5)
    p:assertWaitSignal(winSignal)
    p:driveSignal(winSignal)
    p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent(aftermath)
    p.last = p.player:updateEvent(directorId, 5)
    p:expectSucceeded()
    assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
    p:assertPublicArea()
end

local function completeAt(p, zoneId, uniqueId, questId, eventName)
    talkTo(p, zoneId, uniqueId):expectDelegatedEvent(eventName)
    p:advanceEvent():expectSucceeded()
    p:assertNoQuest(questId)
    assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
end

-- Mock-driven checks of one duty's content script: roster, waves, win and failures.
local function describeContent(spec)
    describe(spec.name .. ' content script', function()
        local starterId = 0x100
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001

        local function load()
            local rec = { ops = {}, spawns = {}, members = {} }
            local spawned = {}
            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId, area)
                rec.spawns[#rec.spawns + 1] = spawnId
                local mob = { actorId = mobBase + #spawned, spawnId = spawnId }
                mob.changeState = function(_, state)
                    rec.ops[#rec.ops + 1] = { tag = 'state', state = state }
                end
                spawned[#spawned + 1] = mob
                -- The mock applies every spawn at once.
                area.mobs[#area.mobs + 1] = mob
                return mob
            end
            worldManager.warpToPublicArea = function(_, _, x, y, z, rot)
                rec.ops[#rec.ops + 1] = { tag = 'eject', x = x, y = y, z = z, rot = rot }
            end

            local env = setmetatable(
                {
                    getWorldManager = function() return worldManager end,
                    getWorldMaster = function() return { actorId = masterId } end,
                    sendSignal = function(name)
                        rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
                    end,
                    bahamut = setmetatable(
                        {
                            ally =
                            {
                                engageTarget = function(actor, target)
                                    rec.ops[#rec.ops + 1] = { tag = 'engage', actor = actor.actorId, target = target.actorId }
                                end,
                            },
                        }, { __index = bahamut }),
                }, { __index = _G })

            local chunk, err = loadfile(spec.path)
            assert(chunk, 'failed to loadfile ' .. spec.path .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()

            local starter = { actorId = starterId, dead = false, privateArea = nil }
            starter.isDead = function(self) return self.dead end
            starter.getPrivateArea = function(self) return self.privateArea end
            -- The quest handle goes invalid on abandonment; a re-add makes a new one.
            local function newRun()
                local run = { valid = true }
                run.isValid = function(self) return self.valid end
                return run
            end

            starter.run = newRun()
            starter.getQuest = function(self, id)
                return id == spec.questId and self.run.valid and self.run or nil
            end
            starter.readd = function(self) self.run = newRun() end
            local director = {}
            director.addMember = function(_, member)
                rec.members[#rec.members + 1] = member
            end
            director.startContentGroup = function()
                rec.ops[#rec.ops + 1] = { tag = 'group' }
            end

            local area = { contentAreaId = 1, runId = 1, players = { starter }, mobs = {} }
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
            area.getContentDirector = function() return director end
            area.sendGameMessage = function(_, owner, id, _, param, count)
                rec.ops[#rec.ops + 1] = { tag = 'msg', owner = owner, id = id, param = param, count = count }
            end
            area.setQuestPhase = function(_, questActorId, phase)
                rec.ops[#rec.ops + 1] = { tag = 'phase', questActorId = questActorId, phase = phase }
            end
            area.contentFinished = function()
                rec.ops[#rec.ops + 1] = { tag = 'finished' }
            end

            content.onCreate(starter, area, director)
            starter.privateArea = { name = spec.content, type = 0, instance = 1 }
            return
            {
                rec = rec,
                area = area,
                starter = starter,
                director = director,
                content = content,
                tick = function(count)
                    for _ = 1, count or 1 do
                        content.onUpdate(starter, area)
                    end
                end,
            }
        end

        local function opsTagged(rec, tag)
            local found = {}
            for _, op in ipairs(rec.ops) do
                if op.tag == tag then
                    found[#found + 1] = op
                end
            end

            return found
        end

        -- Removes every spawned enemy of the current roster, leaving allies standing.
        local function defeatEnemies(w)
            local standing = {}
            for _, mob in ipairs(w.area.mobs) do
                if spec.allySet[mob.spawnId] then
                    standing[#standing + 1] = mob
                end
            end

            w.area.mobs = standing
        end

        local function expectFailure(w, eject)
            local phases = opsTagged(w.rec, 'phase')
            assert(#phases == 1 and phases[1].phase == spec.retryPhase and
                phases[1].questActorId == bahamut.actorId.QUEST_MASK + spec.questId,
                'a failure restores the duty step once')
            local unbound = 0
            for _, op in ipairs(opsTagged(w.rec, 'msg')) do
                if op.id == bahamut.gameMessage.UNBOUND_FROM_DUTY then
                    unbound = unbound + 1
                end
            end

            assert(unbound == 1, 'a failure sends one unbind line')
            assert(#opsTagged(w.rec, 'finished') == 1, 'a failure finishes the content once')
            assert(#opsTagged(w.rec, 'eject') == (eject and 1 or 0))
            assert(#opsTagged(w.rec, 'signal') == 0, 'a failure never raises the win')
        end

        it('rosters the first wave, sends the entry lines, and engages after the delay', function()
            local w = load()
            local firstWave = #spec.allies + #spec.waves[1]
            assert(#w.rec.spawns == firstWave, 'the first wave and the allies spawn at creation')
            for index, spawnId in ipairs(spec.allies) do
                assert(w.rec.spawns[index] == spawnId)
            end

            for index, spawnId in ipairs(spec.waves[1]) do
                assert(w.rec.spawns[#spec.allies + index] == spawnId)
            end

            assert(#w.rec.members == 2 + firstWave and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#opsTagged(w.rec, 'group') == 1)

            w.tick(2)
            local messages = opsTagged(w.rec, 'msg')
            assert(#messages == 1 + #spec.objectives and messages[1].id == bahamut.gameMessage.BOUND_BY_DUTY)
            for index, objective in ipairs(spec.objectives) do
                local line = messages[1 + index]
                assert(line.id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                    line.param == objective[1] and line.count == objective[2])
            end

            assert(#opsTagged(w.rec, 'engage') == 0, 'the wave holds before the engage delay')
            w.tick(5)
            local engages = opsTagged(w.rec, 'engage')
            assert(#engages == #spec.waves[1], 'each enemy of the wave is engaged once, and no ally')
            for _, engage in ipairs(engages) do
                assert(engage.target == starterId)
            end
        end)

        it('sends each wave after the last and raises the win after the final one', function()
            local w = load()
            w.tick(4)
            for index = 2, #spec.waves do
                defeatEnemies(w)
                w.tick(2)
                assert(w.rec.spawns[#w.rec.spawns] ~= spec.waves[index][#spec.waves[index]],
                    'wave ' .. index .. ' waits for the settle delay')
                w.tick()
                local last = w.rec.spawns[#w.rec.spawns]
                assert(last == spec.waves[index][#spec.waves[index]], 'wave ' .. index .. ' follows the last')
                assert(#opsTagged(w.rec, 'signal') == 0, 'the win waits for the final wave')
                w.tick(4)
            end

            defeatEnemies(w)
            w.tick(2)
            assert(#opsTagged(w.rec, 'signal') == 0, 'the win waits for the settle delay')
            w.tick()
            local signals = opsTagged(w.rec, 'signal')
            assert(#signals == 1 and signals[1].name == spec.winSignal)
            w.tick(5)
            assert(#opsTagged(w.rec, 'signal') == 2, 'the win repeats until the waiter takes it')
            assert(#opsTagged(w.rec, 'phase') == 0 and #opsTagged(w.rec, 'finished') == 0,
                'the quest waiter owns the win teardown')
        end)

        it('reads a wave killed before its first sighting as defeated after the grace period', function()
            local w = load()
            defeatEnemies(w)
            w.tick(4)
            assert(#opsTagged(w.rec, 'signal') == 0 and #w.rec.spawns == #spec.allies + #spec.waves[1],
                'an unseen wave waits out the grace period')
            w.tick(4 + 4 * #spec.waves)
            for index = 2, #spec.waves do
                defeatEnemies(w)
                w.tick(4)
            end

            w.tick(4)
            local signals = opsTagged(w.rec, 'signal')
            assert(#signals >= 1 and signals[1].name == spec.winSignal, 'the win still goes out')
        end)

        it('tears down without a phase write when the quest was abandoned', function()
            local w = load()
            w.tick(4)
            w.starter.run.valid = false
            w.content.onAbort(w.starter, w.area, w.director)
            assert(#opsTagged(w.rec, 'phase') == 0, 'an abandoned quest has no phase to restore')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'eject') == 1)
        end)

        it('leaves a run re-added before the next update untouched', function()
            local w = load()
            w.tick(4)
            w.starter.run.valid = false
            w.starter:readd()
            w.tick(2)
            assert(#opsTagged(w.rec, 'phase') == 0, 'the replacement run keeps its own phase')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'signal') == 0)
        end)

        -- Abandonment runs no content hook, so the update notices it, before or after the win.
        for _, afterWin in ipairs({ false, true }) do
            it('closes itself once the quest is abandoned' .. (afterWin and ' after the win' or ''), function()
                local w = load()
                w.tick(4)
                if afterWin then
                    for _ = 2, #spec.waves do
                        defeatEnemies(w)
                        w.tick(4)
                    end

                    defeatEnemies(w)
                    w.tick(4)
                    assert(#opsTagged(w.rec, 'signal') >= 1)
                end

                local signals = #opsTagged(w.rec, 'signal')
                w.starter.run.valid = false
                w.tick(10)
                assert(#opsTagged(w.rec, 'phase') == 0, 'an abandoned quest has no phase to restore')
                assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'eject') == 1)
                assert(#opsTagged(w.rec, 'signal') == signals, 'no win is raised for an abandoned quest')
            end)
        end

        it('fails without an eject on a knockout', function()
            local w = load()
            w.tick(4)
            w.starter.dead = true
            w.tick(3)
            expectFailure(w, false)
        end)

        it('fails with an eject to the entry when the clock runs out', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#opsTagged(w.rec, 'phase') == 0)
            w.tick(2)
            expectFailure(w, true)
            local eject = opsTagged(w.rec, 'eject')[1]
            assert(eject.x == spec.eject.x and eject.z == spec.eject.z)
        end)

        it('fails with an eject once on abort', function()
            local w = load()
            w.tick()
            w.content.onAbort(w.starter, w.area, w.director)
            w.content.onAbort(w.starter, w.area, w.director)
            expectFailure(w, true)
        end)

        it('finishes without touching an owner who left', function()
            local w = load()
            w.tick(4)
            w.starter.privateArea = nil
            w.tick(2)
            assert(#opsTagged(w.rec, 'finished') == 1)
            assert(#opsTagged(w.rec, 'phase') == 0 and #opsTagged(w.rec, 'eject') == 0 and
                #opsTagged(w.rec, 'signal') == 0)
        end)
    end)
end

local function contentSpec(spec)
    spec.allies = spec.allies or {}
    spec.allySet = {}
    for _, spawnId in ipairs(spec.allies) do
        spec.allySet[spawnId] = true
    end

    return spec
end

local function chat(p, text)
    p.last = p.player:sendChat(text)
    p:expectSucceeded()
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

describe('Dendrological Duties walkthrough', function()
    local questId = bahamut.quest.class.conjurer.DENDROLOGICAL_DUTIES
    local questPath = 'scripts/quests/class/cnj/01_Dendrological_Duties.lua'
    local contentPath = 'scripts/instances/quests/Central_Shroud/Dendrological_Duties.lua'
    local directorPath = 'Quest/QuestDirectorCnj20001'
    local contentName = 'SimpleContentCnj20001'
    local winSignal = 'cnj200CoywolvesDefeated'
    local gridania = bahamut.zone.GRIDANIA_206

    local function enterCulling(p)
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded()
        p:assertZone(bahamut.zone.CENTRAL_SHROUD):assertPrivateArea(contentName, 1)
        assertZoneInSpawn(p, contentMobActorId(bahamut.zone.CENTRAL_SHROUD,
            bahamut.battleNpcSpawn.CENTRAL_SHROUD.RABID_COYWOLF_1), 'Cnj200_Rabid_Coywolf_1')
    end

    it('declares the rewards, the culling and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 1760 and reward.gil == 20000 and reward.items[1].itemId == bahamut.item.YEW_RADICAL)
        assert(reward.seal_amount == nil, '1.23b pays no guild marks')
        assert(quest.rewards['telent:briefed'].npcLinkshells[1] == bahamut.npcLinkshell.STILLGLADE_FANE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.dendrologicalDuties.TELENT)
        assert(quest.phases[10].markers[1] == bahamut.journalMarker.dendrologicalDuties.OBJECTIVE)
        assert(quest.phases[20].markers[1] == bahamut.journalMarker.dendrologicalDuties.TELENT2)
        assert(quest.phases[30].markers[1] == bahamut.journalMarker.dendrologicalDuties.SOILEINE)
        assert(quest.offers[1][gridania].Man0g1_Soileine.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        local area = quest.contentAreas.coywolves
        assert(area.content == contentName and area.actor == 'Cnj20001' and
            area.contentZoneId == bahamut.zone.CENTRAL_SHROUD)
        assert(bahamut.instance.lookup[contentName] == 'Central_Shroud/Dendrological_Duties')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer without a level 13 story quest', function()
        local p = newWalk(gridania, 20)
        talkTo(p, gridania, 'Man0g1_Soileine'):expectNoDelegatedEvent('processEventSoileineStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 20', function()
        local p = newWalk(gridania, 19, {}, { storyQuest })
        talkTo(p, gridania, 'Man0g1_Soileine'):expectNoDelegatedEvent('processEventSoileineStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(gridania, 20, {}, { storyQuest })
        talkTo(p, gridania, 'Man0g1_Soileine'):expectDelegatedEvent('processEventSoileineStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('accepts at Soileine into Prog 0 with Telent marked', function()
        local p = newWalk(gridania, 20, {}, { storyQuest })
        talkTo(p, gridania, 'Man0g1_Soileine'):expectDelegatedEvent('processEventSoileineStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId)
        assertStep(p, questId, 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.TELENT, bahamut.questIcon.MAP)
    end)

    it('repeats Soileine\'s reminder before the culling', function()
        local p = walkAt(gridania, 20, questId, 10)
        talkTo(p, gridania, 'Man0g1_Soileine'):expectDelegatedEvent('processEvent010_2')
        p:advanceEvent():expectSucceeded()
        assertStep(p, questId, 10)
    end)

    it('briefs at Telent and keeps Prog 10 when the join prompt is declined', function()
        local p = walkAt(gridania, 20, questId, 0)
        talkTo(p, gridania, 'Telent'):expectDelegatedEvent('processEvent015')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded()
        p:assertZone(gridania):assertPublicArea()
        assertStep(p, questId, 10)

        talkTo(p, gridania, 'Telent'):expectDelegatedEvent('contentsJoinAskInBasaClass')
            :expectNoDelegatedEvent('processEvent015')
    end)

    it('culls the coywolves and returns to Telent at Prog 20', function()
        local p = walkAt(gridania, 20, questId, 0)
        talkTo(p, gridania, 'Telent'):expectDelegatedEvent('processEvent015')
        enterCulling(p)
        assertStep(p, questId, 10)
        winDuty(p, directorPath, winSignal, 'processEvent020')
        p:assertZone(gridania)
        assertStep(p, questId, 20)
    end)

    it('ignores a win signal raised outside the culling', function()
        local p = walkAt(gridania, 20, questId, 10)
        p:driveSignal(winSignal)
        assertStep(p, questId, 10)
    end)

    it('reports to Telent and pays at Soileine', function()
        local p = walkAt(gridania, 20, questId, 20)
        stepTalk(p, gridania, 'Telent', questId, 'processEvent030', 30)
        talkTo(p, gridania, 'Telent'):expectDelegatedEvent('processEvent030_2')
        p:advanceEvent():expectSucceeded()
        p:assertQuestEnpc(questId, bahamut.enpcClass.SOILEINE, bahamut.questIcon.PLATE)
        completeAt(p, gridania, 'Man0g1_Soileine', questId, 'processEvent040')
    end)

    it('holds the reward while another class is active and pays once as a Conjurer again', function()
        local p = walkAt(gridania, 20, questId, 30)

        chat(p, '!setjob fisher')
        talkOffClass(p, gridania, 'Man0g1_Soileine', 'processEvent040')
        p:assertHasQuest(questId)
        assertStep(p, questId, 30)

        chat(p, '!setjob conjurer')
        completeAt(p, gridania, 'Man0g1_Soileine', questId, 'processEvent040')
    end)

    describeContent(contentSpec(
        {
            name = 'Dendrological Duties',
            path = contentPath,
            content = contentName,
            questId = questId,
            winSignal = winSignal,
            retryPhase = 10,
            eject = { x = 726.000, z = -850.000 },
            waves =
            {
                { bahamut.battleNpcSpawn.CENTRAL_SHROUD.RABID_COYWOLF_1 },
                { bahamut.battleNpcSpawn.CENTRAL_SHROUD.RABID_COYWOLF_2 },
                { bahamut.battleNpcSpawn.CENTRAL_SHROUD.RABID_COYWOLF_3 },
                { bahamut.battleNpcSpawn.CENTRAL_SHROUD.RABID_COYWOLF_4 },
                { bahamut.battleNpcSpawn.CENTRAL_SHROUD.ALPHA_COYWOLF_1 },
            },
            objectives =
            {
                { bahamut.displayName.RABID_COYWOLF, 4 },
                { bahamut.displayName.ALPHA_COYWOLF, 1 },
            },
        }))
end)

describe('Good Knight, Sweet Dreams walkthrough', function()
    local questId = bahamut.quest.class.conjurer.GOOD_KNIGHT_SWEET_DREAMS
    local prerequisite = bahamut.quest.class.conjurer.DENDROLOGICAL_DUTIES
    local questPath = 'scripts/quests/class/cnj/02_Good_Knight_Sweet_Dreams.lua'
    local contentPath = 'scripts/instances/quests/Central_Shroud/Good_Knight_Sweet_Dreams.lua'
    local contentName = 'SimpleContentCnj30001'
    local winSignal = 'cnj300ElementalsDefeated'
    local gridania = bahamut.zone.GRIDANIA_206
    local shroud = bahamut.zone.CENTRAL_SHROUD

    it('declares the rewards, the duty and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 3420 and reward.gil == 30000 and reward.items == nil and reward.seal_amount == nil)
        local markers = bahamut.journalMarker.goodKnightSweetDreams
        assert(quest.phases[0].markers[1] == markers.OBJECTIVE)
        assert(quest.phases[10].markers[1] == markers.OBJECTIVE2)
        assert(quest.phases[10].enpcs[1].icon == bahamut.questIcon.HIDE)
        assert(quest.phases[20].markers[1] == markers.SOILEINE)
        assert(quest.phases[30].markers[1] == markers.OBJECTIVE3)
        assert(quest.phases[40].markers[1] == markers.NEWLY_OUTFITTED_KNIGHT)
        assert(quest.phases[50].markers[1] == markers.OBJECTIVE4)
        assert(quest.phases[60].markers[1] == markers.SOILEINE2)
        assert(quest.offers[1].priority == bahamut.questPriority.OFFER)
        local area = quest.contentAreas.amberscale
        assert(area.content == contentName and area.actor == 'Cnj30001' and area.contentZoneId == shroud)
        assert(bahamut.instance.lookup[contentName] == 'Central_Shroud/Good_Knight_Sweet_Dreams')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
    end)

    it('does not offer without Dendrological Duties', function()
        local p = newWalk(gridania, 30)
        talkTo(p, gridania, 'Man0g1_Soileine'):expectNoDelegatedEvent('processEventSoileineStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 30', function()
        local p = newWalk(gridania, 29, {}, { prerequisite })
        talkTo(p, gridania, 'Man0g1_Soileine'):expectNoDelegatedEvent('processEventSoileineStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(gridania, 30, {}, { prerequisite })
        talkTo(p, gridania, 'Man0g1_Soileine'):expectDelegatedEvent('processEventSoileineStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    describeContent(contentSpec(
        {
            name = 'Good Knight, Sweet Dreams',
            path = contentPath,
            content = contentName,
            questId = questId,
            winSignal = winSignal,
            retryPhase = 10,
            eject = { x = -543.790, z = -511.350 },
            allies = { bahamut.battleNpcSpawn.CENTRAL_SHROUD.MORYS_1 },
            waves =
            {
                {
                    bahamut.battleNpcSpawn.CENTRAL_SHROUD.FIRE_ELEMENTAL_1,
                    bahamut.battleNpcSpawn.CENTRAL_SHROUD.ICE_ELEMENTAL_1,
                    bahamut.battleNpcSpawn.CENTRAL_SHROUD.WIND_ELEMENTAL_1,
                    bahamut.battleNpcSpawn.CENTRAL_SHROUD.EARTH_ELEMENTAL_1,
                    bahamut.battleNpcSpawn.CENTRAL_SHROUD.LIGHTNING_ELEMENTAL_1,
                    bahamut.battleNpcSpawn.CENTRAL_SHROUD.WATER_ELEMENTAL_1,
                },
            },
            objectives =
            {
                { bahamut.displayName.FIRE_ELEMENTAL_3204601,      1 },
                { bahamut.displayName.ICE_ELEMENTAL_3204701,       1 },
                { bahamut.displayName.WIND_ELEMENTAL_3204801,      1 },
                { bahamut.displayName.EARTH_ELEMENTAL_3204901,     1 },
                { bahamut.displayName.LIGHTNING_ELEMENTAL_3205001, 1 },
                { bahamut.displayName.WATER_ELEMENTAL_3205101,     1 },
            },
        }))
end)
