-----------------------------------
-- Spec: Gladiator class quests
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
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/data/instance_routes.lua')

-- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
local contentAreaType = 1

local function newWalk(zoneId, level, opts)
    opts = opts or {}
    local p = bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = bahamut.classId.GLA,
            level = level,
            quests = opts.quests or {},
            completed = opts.completed or {},
            gmLevel = 3,
        })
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

-- Answers the switchEvent topic list with (nav 0, row): two int32 Lua params,
-- the second the 1-based row.
local function chooseTopicRow(p, row)
    p.last = p.player:updateEvent(nil, nil, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, 0, row })
    return p
end

local function seedProg(p, questId, prog)
    p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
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

-- A content member's actor id: the zone's content band plus spawn id % 1000.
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

-- Drives a bout from the director notice to the aftermath scene and its close.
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
    assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1, 'the win sends one unbind line')
end

-- Mock-driven checks of one duty script across abandonment, re-adding and its own failures.
local function describeDutyRun(spec)
    describe(spec.name .. ' content script', function()
        local starterId = 0x100
        local masterId = 0x5FF80001

        local function load()
            local rec = { ops = {} }
            local spawned = 0
            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId, area)
                spawned = spawned + 1
                local mob = { actorId = 0x4F000000 + spawned, spawnId = spawnId }
                mob.changeState = function() end
                area.mobs[#area.mobs + 1] = mob
                return mob
            end
            local function eject()
                rec.ops[#rec.ops + 1] = { tag = 'eject' }
            end
            worldManager.warpToPublicArea = eject
            worldManager.changeZone = eject

            local env = setmetatable(
                {
                    getWorldManager = function() return worldManager end,
                    getWorldMaster = function() return { actorId = masterId } end,
                    sendSignal = function(name)
                        rec.ops[#rec.ops + 1] = { tag = 'signal', name = name }
                    end,
                    bahamut = setmetatable(
                        {
                            ally = { engageTarget = function() end },
                        }, { __index = bahamut }),
                }, { __index = _G })

            local chunk, err = loadfile(spec.path)
            assert(chunk, 'failed to loadfile ' .. spec.path .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()

            local starter = { actorId = starterId, dead = false, privateArea = nil }
            starter.currentParty = { addMember = function() end }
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

            local director = { addMember = function() end, startContentGroup = function() end }
            local area = { contentAreaId = 1, runId = 1, players = { starter }, mobs = {} }
            area.getPlayers = function(self)
                local index = 0
                return function()
                    index = index + 1
                    return self.players[index]
                end
            end
            area.getMobs = function(self) return self.mobs end
            area.getContentDirector = function() return director end
            area.sendGameMessage = function(_, _, id)
                rec.ops[#rec.ops + 1] = { tag = 'msg', id = id }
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

        it('restores the duty step once on a knockout', function()
            local w = load()
            w.tick()
            w.starter.dead = true
            w.tick(3)
            local phases = opsTagged(w.rec, 'phase')
            assert(#phases == 1 and phases[1].phase == spec.retryPhase and
                phases[1].questActorId == bahamut.actorId.QUEST_MASK + spec.questId,
                'a failure restores the duty step once')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'eject') == 0)
        end)

        it('tears down without a phase write when the quest was abandoned', function()
            local w = load()
            w.tick(2)
            w.starter.run.valid = false
            w.content.onAbort(w.starter, w.area, w.director)
            assert(#opsTagged(w.rec, 'phase') == 0, 'an abandoned quest has no phase to restore')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'eject') == 1)
        end)

        it('closes itself without a phase write once the quest is abandoned', function()
            local w = load()
            w.tick(2)
            w.starter.run.valid = false
            w.tick(10)
            assert(#opsTagged(w.rec, 'phase') == 0, 'an abandoned quest has no phase to restore')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'eject') == 1)
            assert(#opsTagged(w.rec, 'signal') == 0, 'no win is raised for an abandoned quest')
        end)

        it('leaves a run re-added before the next update untouched', function()
            local w = load()
            w.tick(2)
            w.starter.run.valid = false
            w.starter:readd()
            w.tick(2)
            assert(#opsTagged(w.rec, 'phase') == 0, 'the replacement run keeps its own phase')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'signal') == 0)
        end)
    end)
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

describe('All Bark and No Bite walkthrough', function()
    local questId = bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE
    local questPath = 'scripts/quests/class/gla/01_All_Bark_and_No_Bite.lua'
    local directorPath = 'Quest/QuestDirectorGla20001'
    local contentName = 'SimpleContentGla20001'
    local winSignal = 'gla200ChallengerDefeated'
    local storyDone = { bahamut.quest.mainScenario.CALAMITY_COMETH }
    local challengerId = contentActorId(bahamut.zone.ULDAH_209,
        bahamut.battleNpcSpawn.ULDAH_209.ALA_MHIGAN_CHALLENGER_1)

    local function start(prog, level, completed)
        local p = newWalk(bahamut.zone.ULDAH_209, level or 20,
            {
                quests = prog ~= nil and { { id = questId, phase = prog } } or {},
                completed = completed or storyDone,
            })
        if prog ~= nil then
            seedProg(p, questId, prog)
        end

        return p
    end

    local function enterBout()
        local p = start(0)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(contentName, contentAreaType)
        assertSpawned(p, challengerId, 'the Ala Mhigan challenger')
        return p
    end

    it('declares the rewards, the bout and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 1760 and reward.gil == 20000)
        assert(#reward.items == 1 and reward.items[1].itemId == bahamut.item.IRON_SHORTSWORD)
        assert(quest.rewards['challenger:defeated'].npcLinkshells[1] == bahamut.npcLinkshell.COLISEUM)
        assert(quest.offers[1][bahamut.zone.ULDAH].Lulutsu.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.allBarkAndNoBite.LULUTSU)
        assert(quest.phases[20].enpcs[1].icon == bahamut.questIcon.PLATE)
        local area = quest.contentAreas.bout
        assert(area.content == contentName and area.actor == 'Gla20001' and
            area.contentZoneId == bahamut.zone.ULDAH_209)
        assert(bahamut.instance.lookup[contentName] == 'Uldah/All_Bark_and_No_Bite')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
    end)

    it('does not offer before a city-state level 13 story quest', function()
        local p = start(nil, 20, {})
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectNoDelegatedEvent('processEventLulutsuStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 20', function()
        local p = start(nil, 19)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectNoDelegatedEvent('processEventLulutsuStart')
        p:assertNoQuest(questId)
    end)

    it('accepts at Lulutsu into Prog 0', function()
        local p = start(nil)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('processEventLulutsuStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p, questId) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.LULUTSU, bahamut.questIcon.MAP)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = start(nil)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('processEventLulutsuStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('stays in the lobby when the join ask is declined', function()
        local p = start(0)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded():expectNoDelegatedEvent('processEvent010')
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea()
        assert(progOf(p, questId) == 0)
    end)

    it('wins the bout and returns to Lulutsu at Prog 20', function()
        local p = enterBout()
        winDuty(p, directorPath, winSignal, 'processEvent020')
        p:assertPhase(questId, 20)
        assert(progOf(p, questId) == 20, 'the win moves the Prog to 20, got ' .. tostring(progOf(p, questId)))
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.LULUTSU, bahamut.questIcon.PLATE)
    end)

    it('ignores a win signal raised outside the bout', function()
        local p = start(0)
        p:driveSignal(winSignal)
        p:assertPhase(questId, 0):assertPublicArea()
        assert(progOf(p, questId) == 0)
    end)

    -- Abandoning and re-adding during the reward scene must leave the new run unsettled.
    it('does not complete a run replaced during the reward scene', function()
        local p = start(20)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('processEvent030')
        p.player:sendChat('!quest remove ' .. questId)
        p.player:sendChat('!quest add ' .. questId)
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
    end)

    it('holds the reward while another class is active and pays once as a Gladiator again', function()
        local p = start(20)

        chat(p, '!setjob fisher')
        talkOffClass(p, bahamut.zone.ULDAH_209, 'Lulutsu', 'processEvent030')
        p:assertHasQuest(questId):assertPhase(questId, 20)
        assert(progOf(p, questId) == 20, 'an off-class talk keeps Prog 20, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob gladiator')
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(questId)
    end)

    it('completes at Lulutsu after the bout', function()
        local p = start(20)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(questId)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectNoDelegatedEvent('processEventLulutsuStart')
            :expectNoDelegatedEvent('processEvent030')
    end)
end)

describe('Unalienable Rights walkthrough', function()
    local questId = bahamut.quest.class.gladiator.UNALIENABLE_RIGHTS
    local questPath = 'scripts/quests/class/gla/02_Unalienable_Rights.lua'
    local directorPath = 'Quest/QuestDirectorGla30001'
    local contentName = 'SimpleContentGla30001'
    local winSignal = 'gla300JmoldvaDefeated'
    local prerequisite = { bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE }
    local jmoldvaId = contentActorId(bahamut.zone.GRIDANIA_206, bahamut.battleNpcSpawn.GRIDANIA_206.JMOLDVA_1)

    local function start(zoneId, prog, level, completed)
        local p = newWalk(zoneId, level or 30,
            {
                quests = prog ~= nil and { { id = questId, phase = prog } } or {},
                completed = completed or prerequisite,
            })
        if prog ~= nil then
            seedProg(p, questId, prog)
        end

        return p
    end

    local function assertProg(p, prog)
        p:assertPhase(questId, prog)
        assert(progOf(p, questId) == prog, 'expected Prog ' .. prog .. ', got ' .. tostring(progOf(p, questId)))
    end

    it('declares the rewards, the challenge and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 3420 and reward.gil == 30000 and reward.items == nil)
        assert(quest.phases[15].markers[1] == bahamut.journalMarker.unalienableRights.JMOLDVA)
        assert(quest.phases[60].markers[1] == bahamut.journalMarker.unalienableRights.LULUTSU2)
        local area = quest.contentAreas.challenge
        assert(area.content == contentName and area.actor == 'Gla30001' and
            area.contentZoneId == bahamut.zone.GRIDANIA_206)
        assert(bahamut.instance.lookup[contentName] == 'Gridania/Unalienable_Rights')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
    end)

    -- Without All Bark and No Bite, Lulutsu's offer is that quest's, not this one.
    it('does not offer before All Bark and No Bite', function()
        local p = start(bahamut.zone.ULDAH_209, nil, 30, { bahamut.quest.mainScenario.CALAMITY_COMETH })
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('processEventLulutsuStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE):assertNoQuest(questId)
    end)

    it('accepts at Lulutsu into Prog 0', function()
        local p = start(bahamut.zone.ULDAH_209, nil)
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('processEventLulutsuStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId)
        assertProg(p, 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.MIOUNNE, bahamut.questIcon.MAP)
    end)

    it('sends the gladiator from Miounne to Willelda', function()
        local p = start(bahamut.zone.GRIDANIA, 0)
        talkTo(p, bahamut.zone.GRIDANIA, 'Miounne'):expectEventFn('switchEvent')
        chooseTopicRow(p, 1):expectSucceeded():expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
        assertProg(p, 10)
    end)

    it('holds at Willelda until her choice is accepted', function()
        local p = start(bahamut.zone.GRIDANIA_206, 10)
        talkTo(p, bahamut.zone.GRIDANIA_206, 'Willelda'):expectDelegatedEvent('processEvent025')
        p:advanceEvent(2):expectSucceeded()
        assertProg(p, 10)
        talkTo(p, bahamut.zone.GRIDANIA_206, 'Willelda'):expectDelegatedEvent('processEvent025')
        p:advanceEvent(1):expectSucceeded()
        assertProg(p, 15)
    end)

    it('fights J\'moldva and returns to Willelda at Prog 20', function()
        local p = start(bahamut.zone.GRIDANIA_206, 15)
        talkTo(p, bahamut.zone.GRIDANIA_206, 'Jmoldva'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPrivateArea(contentName, contentAreaType)
        assertSpawned(p, jmoldvaId, 'J\'moldva')
        winDuty(p, directorPath, winSignal, 'processEvent040')
        assertProg(p, 20)
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPublicArea()
    end)

    -- The Lancer sections hold Willelda and J'moldva at the active tier in zone 206, where a variant
    -- entry outranks the city fallback; these routes register there at the default tier and never tie.
    it('registers Willelda and J\'moldva under zone 206 at the default tier', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local found = { Willelda = 0, Jmoldva = 0 }
        for _, section in ipairs(quest.sections) do
            for npc in pairs(found) do
                local cityRoutes = section[bahamut.zone.GRIDANIA]
                assert(cityRoutes == nil or cityRoutes[npc] == nil, npc .. ' must not register under the city zone')
                local variantRoutes = section[bahamut.zone.GRIDANIA_206]
                if variantRoutes ~= nil and variantRoutes[npc] ~= nil then
                    assert(section.priority == bahamut.questPriority.DEFAULT, npc .. ' registers at the default tier')
                    found[npc] = found[npc] + 1
                end
            end
        end

        assert(found.Willelda == 1 and found.Jmoldva == 2, 'each Gladiator step registers once under zone 206')
    end)

    describe('beside a held A Wailing Welcome', function()
        local lancerQuest = bahamut.quest.class.lancer.A_WAILING_WELCOME

        local function startBeside(prog, lancerProg)
            local p = newWalk(bahamut.zone.GRIDANIA_206, 30,
                {
                    quests = { { id = questId, phase = prog }, { id = lancerQuest, phase = lancerProg } },
                    completed = prerequisite,
                })
            seedProg(p, questId, prog)
            seedProg(p, lancerQuest, lancerProg)
            return p
        end

        it('answers Willelda with the Gladiator choice while the Lancer quest sits at J\'moldva', function()
            local p = startBeside(10, 10)
            talkTo(p, bahamut.zone.GRIDANIA_206, 'Willelda'):expectDelegatedEvent('processEvent025')
            p:advanceEvent(1):expectSucceeded()
            assertProg(p, 15)
            assert(progOf(p, lancerQuest) == 10, 'the Lancer quest keeps its own step')
        end)

        it('answers J\'moldva with the Gladiator challenge while the Lancer quest sits at Willelda', function()
            local p = startBeside(15, 30)
            talkTo(p, bahamut.zone.GRIDANIA_206, 'Jmoldva'):expectDelegatedEvent('contentsJoinAskInBasaClass')
            p:advanceEvent(0):expectSucceeded()
            assertProg(p, 15)
            assert(progOf(p, lancerQuest) == 30, 'the Lancer quest keeps its own step')
        end)

        it('answers J\'moldva with the Gladiator Echo while the Lancer quest sits at Willelda', function()
            local p = startBeside(20, 30)
            talkTo(p, bahamut.zone.GRIDANIA_206, 'Jmoldva'):expectDelegatedEvent('processEvent050')
            p:advanceEvent(1):expectSucceeded()
            assertProg(p, 30)
            assert(progOf(p, lancerQuest) == 30, 'the Lancer quest keeps its own step')
        end)

        -- A shared step is the Lancer step's, and the two never tie into a dispatch error.
        it('lets the Lancer step answer a shared J\'moldva talk', function()
            local p = startBeside(15, 20)
            talkTo(p, bahamut.zone.GRIDANIA_206, 'Jmoldva'):expectDelegatedEvent('processEvent030')
                :expectNoDelegatedEvent('contentsJoinAskInBasaClass')
            p:advanceEvent():expectSucceeded()
            assertProg(p, 15)
            assert(progOf(p, lancerQuest) == 30, 'the Lancer report moves its own quest')
        end)
    end)
end)

describe('Thrill of the Fight walkthrough', function()
    local questId = bahamut.quest.class.gladiator.THRILL_OF_THE_FIGHT
    local questPath = 'scripts/quests/class/gla/03_Thrill_of_the_Fight.lua'
    local prerequisite = { bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE, bahamut.quest.class.gladiator.UNALIENABLE_RIGHTS }

    local function start(zoneId, prog, level, completed)
        local p = newWalk(zoneId, level or 36,
            {
                quests = prog ~= nil and { { id = questId, phase = prog } } or {},
                completed = completed or prerequisite,
            })
        if prog ~= nil then
            seedProg(p, questId, prog)
        end

        return p
    end

    it('declares the rewards, both bouts and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 4720 and reward.gil == 36000)
        assert(quest.contentAreas.bladedancer.content == 'SimpleContentGla30601')
        assert(quest.contentAreas.challenger.content == 'SimpleContentGla30602')
        assert(quest.contentAreas.challenger.director == 'Quest/QuestDirectorGla30602')
        assert(quest.phases[40].markers[1] == bahamut.journalMarker.thrillOfTheFight.OBJECTIVE)
        assert(quest.phases[55].markers[1] == bahamut.journalMarker.thrillOfTheFight.LULUTSU)
        assert(bahamut.instance.lookup.SimpleContentGla30601 == 'Uldah/Thrill_of_the_Fight')
        assert(bahamut.instance.lookup.SimpleContentGla30602 == 'Uldah/Thrill_of_the_Fight_Echo')
    end)

    it('does not offer before Unalienable Rights', function()
        local p = start(bahamut.zone.ULDAH_209, nil, 36, { bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE })
        talkTo(p, bahamut.zone.ULDAH_209, 'Lulutsu'):expectDelegatedEvent('processEventLulutsuStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(bahamut.quest.class.gladiator.UNALIENABLE_RIGHTS):assertNoQuest(questId)
    end)
end)

describeDutyRun(
    {
        name = 'All Bark and No Bite',
        path = 'scripts/instances/quests/Uldah/All_Bark_and_No_Bite.lua',
        content = 'SimpleContentGla20001',
        questId = bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE,
        retryPhase = 0,
    })

describeDutyRun(
    {
        name = 'Unalienable Rights',
        path = 'scripts/instances/quests/Gridania/Unalienable_Rights.lua',
        content = 'SimpleContentGla30001',
        questId = bahamut.quest.class.gladiator.UNALIENABLE_RIGHTS,
        retryPhase = 15,
    })

describeDutyRun(
    {
        name = 'Thrill of the Fight bladedancer',
        path = 'scripts/instances/quests/Uldah/Thrill_of_the_Fight.lua',
        content = 'SimpleContentGla30601',
        questId = bahamut.quest.class.gladiator.THRILL_OF_THE_FIGHT,
        retryPhase = 5,
    })

describeDutyRun(
    {
        name = 'Thrill of the Fight Echo',
        path = 'scripts/instances/quests/Uldah/Thrill_of_the_Fight_Echo.lua',
        content = 'SimpleContentGla30602',
        questId = bahamut.quest.class.gladiator.THRILL_OF_THE_FIGHT,
        retryPhase = 24,
    })
