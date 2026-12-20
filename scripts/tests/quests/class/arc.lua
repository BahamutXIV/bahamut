-----------------------------------
-- Spec: Archer class quests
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

local ARCHER = 7
local storyQuest = bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS
-- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
local questCompleteText = 25086

local function newWalk(zoneId, level, quests, completed)
    return bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = ARCHER,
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

describe('Filling the Quiver walkthrough', function()
    local questId = bahamut.quest.class.archer.FILLING_THE_QUIVER
    local questPath = 'scripts/quests/class/arc/01_Filling_the_Quiver.lua'
    local contentPath = 'scripts/instances/quests/North_Shroud/Filling_the_Quiver.lua'
    local contentName = 'SimpleContentArc20001'
    local winSignal = 'arc200InvadersDefeated'
    local gridania = bahamut.zone.GRIDANIA_206
    local shroud = bahamut.zone.NORTH_SHROUD

    it('declares the rewards, the battle and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 1760 and reward.gil == 20000 and reward.items[1].itemId == bahamut.item.ELM_VELOCITY_BOW)
        assert(reward.seal_amount == nil, '1.23b pays no guild marks')
        assert(quest.rewards['keelty:briefed'].npcLinkshells[1] == bahamut.npcLinkshell.QUIVERS_HOLD)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.fillingTheQuiver.KEELTY)
        assert(quest.phases[10].markers[1] == bahamut.journalMarker.fillingTheQuiver.OBJECTIVE)
        assert(quest.phases[10].enpcs[1].icon == bahamut.questIcon.HIDE)
        assert(quest.phases[20].markers[1] == bahamut.journalMarker.fillingTheQuiver.OBJECTIVE2)
        assert(quest.phases[30].markers[1] == bahamut.journalMarker.fillingTheQuiver.NONOLATO)
        assert(quest.offers[1][gridania].Nonolato.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        local area = quest.contentAreas.invaders
        assert(area.content == contentName and area.actor == 'Arc20001' and area.contentZoneId == shroud)
        assert(bahamut.instance.lookup[contentName] == 'North_Shroud/Filling_the_Quiver')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer without a level 13 story quest', function()
        local p = newWalk(gridania, 20)
        talkTo(p, gridania, 'Nonolato'):expectNoDelegatedEvent('processEventNonolatoStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 20', function()
        local p = newWalk(gridania, 19, {}, { storyQuest })
        talkTo(p, gridania, 'Nonolato'):expectNoDelegatedEvent('processEventNonolatoStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(gridania, 20, {}, { storyQuest })
        talkTo(p, gridania, 'Nonolato'):expectDelegatedEvent('processEventNonolatoStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('ignores a win signal raised outside the battle', function()
        local p = walkAt(shroud, 20, questId, 20)
        p:driveSignal(winSignal)
        assertStep(p, questId, 20)
    end)

    for _, answer in ipairs({ 1, 2 }) do
        it('pays at Nonolato whichever way the report is answered (' .. answer .. ')', function()
            local p = walkAt(gridania, 20, questId, 30)
            p:assertQuestEnpc(questId, bahamut.enpcClass.NONOLATO, bahamut.questIcon.PLATE)
            talkTo(p, gridania, 'Nonolato'):expectDelegatedEvent('processEvent050')
            p:advanceEvent(answer):expectSucceeded()
            p:assertNoQuest(questId)
            assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        end)
    end

    it('holds the pay while another class is active and pays once as an Archer again', function()
        local p = walkAt(gridania, 20, questId, 30)

        chat(p, '!setjob fisher')
        talkOffClass(p, gridania, 'Nonolato', 'processEvent050')
        p:assertHasQuest(questId)
        assertStep(p, questId, 30)

        chat(p, '!setjob archer')
        talkTo(p, gridania, 'Nonolato'):expectDelegatedEvent('processEvent050')
        p:advanceEvent(1):expectSucceeded()
        p:assertNoQuest(questId)
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
    end)

    describeContent(contentSpec(
        {
            name = 'Filling the Quiver',
            path = contentPath,
            content = contentName,
            questId = questId,
            winSignal = winSignal,
            retryPhase = 20,
            eject = { x = -1356.240, z = -2104.540 },
            waves =
            {
                {
                    bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_1,
                    bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_2,
                    bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_3,
                    bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_4,
                    bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_INVADER_5,
                },
            },
            objectives = { { bahamut.displayName.YARZON_INVADER, 5 } },
        }))
end)
