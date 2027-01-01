-----------------------------------
-- Spec: Dragoon job quests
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
dofile('scripts/enum/action.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/data/instance_routes.lua')

describe('Eye of the Dragon', function()
    local questId = bahamut.quest.job.dragoon.EYE_OF_THE_DRAGON
    local questPath = 'scripts/quests/job/drg/01_Eye_of_the_Dragon.lua'
    local contentPath = 'scripts/instances/quests/East_Shroud/Eye_of_the_Dragon.lua'
    local contentName = 'SimpleContentDrg0j101'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorDrg0j101'
    local winSignal = 'drg0j1EnemiesDefeated'
    local gridania = bahamut.zone.GRIDANIA_206
    local coerthas = bahamut.zone.COERTHAS_CENTRAL_HIGHLANDS
    local shroud = bahamut.zone.EAST_SHROUD
    local soul = bahamut.item.SOUL_OF_THE_DRAGOON
    local hymn = bahamut.item.THE_KEEPERS_HYMN
    local progName = 'Quest[' .. questId .. ']Prog'
    -- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
    local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
    local questCompleteText = 25086
    local journalUpdatedText = 25116

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- The harness seeds one class level, so the Lancer level comes from the GM commands.
    local function start(zoneId, prog, opts)
        opts = opts or {}
        local quests = {}
        if prog ~= nil then
            local journal = { [0] = 0, [10] = 1, [20] = 2 }
            quests[1] = { id = questId, phase = journal[prog] }
        end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = bahamut.classId.PUG,
                level = opts.pugilist or 15,
                quests = quests,
                gmLevel = 4,
            })
        if prog ~= nil then
            p.player:seedCharVar(progName, prog)
        end

        chat(p, '!setjob lancer')
        chat(p, '!setplayerlevel ' .. (opts.lancer or 30))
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

    local function pushEntry(p)
        return p:trigger(actorIn(p, shroud, 'Drg0j1_Battle_Entry'), 'pushDefault', 'push'):expectSucceeded()
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
    end

    local function messageIndex(p, textId)
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            if messageOpcodes[packet.opcode] and packet.payload[5] + packet.payload[6] * 0x100 == textId then
                return index
            end
        end

        return nil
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

    -- The GM echo (SendMessage, opcode 0x0003) reports how many job actions were already known.
    local function hasChat(p, expected)
        for sendIndex = 1, #p.last.clientSends do
            local send = p.last.clientSends[sendIndex]
            if send.opcode == 0x0003 then
                local text = {}
                for index = 0x25, 0x24 + 0x200 do
                    local byte = send.payload[index]
                    if not byte or byte == 0 then
                        break
                    end

                    text[#text + 1] = string.char(byte)
                end

                if table.concat(text):find(expected, 1, true) then
                    return true
                end
            end
        end

        return false
    end

    local function keyItems(p, itemId)
        return p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, itemId)
    end

    local function enterDuty()
        local p = start(shroud, 10)
        pushEntry(p):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded()
        p:assertZone(shroud):assertPrivateArea(contentName, 1)
        return p
    end

    -- Content member 0x40000 + the member numbers 110 to 113 of the four spawn rows.
    local function enemyId(member)
        return 1073741824 + shroud * 524288 + 0x40000 + member
    end

    local function watchDuty(p)
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)
        return directorId
    end

    local function openWinScene(p, directorId)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('processEventNQ')
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0,
            'the objectives line follows the scene')
    end

    local function winDuty(p)
        local directorId = watchDuty(p)
        p:driveSignal(winSignal)
        openWinScene(p, directorId)
        p:advanceEvent():expectSucceeded():expectEnd()
    end

    -- Settlement reads the stored Prog, which a seeded var does not write.
    local function wonDuty()
        local p = enterDuty()
        winDuty(p)
        assert(progOf(p) == 20)
        -- The warp out of the duty holds commands until its zone-in completes.
        p.player:completeZoneIn()
        chat(p, '!zone ' .. coerthas)
        p.player:completeZoneIn()
        return p
    end

    local function playTurnIn(p)
        talkTo(p, coerthas, 'Alberic'):expectDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventKokuti')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
    end

    local function assertPaidOnce(p)
        p:assertNoQuest(questId)
        assert(keyItems(p, soul) == 1, 'one Soul of the Dragoon')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1, 'one Keeper\'s Hymn')
        chat(p, '!addactions drg')
        assert(hasChat(p, '; 1 already known.'), 'Jump should be learned once')
    end

    local function assertUnpaid(p)
        p:assertHasQuest(questId)
        assert(progOf(p) == 20, 'the turn-in waits at Prog 20, got ' .. tostring(progOf(p)))
        assert(keyItems(p, soul) == 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 0)
    end

    it('declares the native reward, the duty and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 2661 and reward.gil == nil and reward.keyItems == nil and reward.commands == nil)
        assert(#reward.items == 1 and reward.items[1].itemId == 3020410 and reward.items[1].quantity == 1)
        assert(quest.rewards['command:learned'].commands[1] == 27266)
        assert(quest.canCompleteQuest() == false, 'the engine must not repeat the objectives line')
        local area = quest.contentAreas.crabs
        assert(area.content == contentName and area.actor == 'Drg0j101' and area.contentZoneId == shroud and
            area.maxPartySize == 4)
        assert(quest.phases[0].markers[1] == 11226001)
        assert(quest.phases[1].markers[1] == 11226002)
        assert(quest.phases[2].markers[1] == 11226003)
        local trigger = quest.phases[1].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == 'Drg0j1_Battle_Entry')
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(bahamut.instance.lookup[contentName] == 'East_Shroud/Eye_of_the_Dragon')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('asks for the offer greeting the argument 1 picks', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local asked
        quest.event = function(_, ...)
            asked = { ... }
            local step = {}
            step.actor = function() return step end
            step.expect = function() return step end
            return step
        end
        quest.lambda = function() return {} end
        quest.sequence = function() return {} end
        local savedGetStaticActor = _G.getStaticActor
        _G.getStaticActor = function() return {} end
        local ok, err = pcall(quest.offers[1][gridania].Haurtefert.onTrigger)
        _G.getStaticActor = savedGetStaticActor
        assert(ok, err)
        assert(#asked == 2 and asked[1] == 'processEventStart' and asked[2] == 1)
    end)

    it('offers at Haurtefert and accepts into Prog 0', function()
        local p = start(gridania, nil)
        talkTo(p, gridania, 'Haurtefert'):expectDelegatedEvent('processEventStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.ALBERIC, bahamut.questIcon.MAP)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = start(gridania, nil)
        talkTo(p, gridania, 'Haurtefert'):expectDelegatedEvent('processEventStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    for name, levels in pairs({ ['Lancer 30'] = { lancer = 29 }, ['Pugilist 15'] = { pugilist = 14 } }) do
        it('does not offer below ' .. name, function()
            local p = start(gridania, nil, levels)
            talkTo(p, gridania, 'Haurtefert'):expectNoDelegatedEvent('processEventStart')
            p:assertNoQuest(questId)
        end)
    end

    for _, prog in ipairs({ 0, 10, 20 }) do
        it('repeats Haurtefert\'s reminder at Prog ' .. prog, function()
            local p = start(gridania, prog)
            talkTo(p, gridania, 'Haurtefert'):expectDelegatedEvent('processEventStartAfter')
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == prog)
        end)
    end

    it('briefs at Alberic and arms the duty entry', function()
        local p = start(coerthas, 0)
        talkTo(p, coerthas, 'Alberic'):expectDelegatedEvent('processEventAlberic')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, 'Drg0j1_Battle_Entry')

        talkTo(p, coerthas, 'Alberic'):expectDelegatedEvent('processEventAlbericAfter')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    it('stays outside when the join ask is declined', function()
        local p = start(shroud, 10)
        pushEntry(p):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded()
        p:assertZone(shroud):assertPublicArea()
        assert(progOf(p) == 10)
    end)

    it('enters the duty with the ironshell and three crabfishers', function()
        local p = enterDuty()
        assert(p:findDirector(directorPath) ~= 0, 'the duty director should be the content area\'s own')
        local spawned = {}
        for index = 1, #p.last.zoneInClientSends do
            local packet = p.last.zoneInClientSends[index]
            if packet.opcode == 0x00CA then
                spawned[packet.sourceId] = true
            end
        end

        for member = 110, 113 do
            assert(spawned[enemyId(member)], 'the zone-in must spawn member ' .. member)
        end
    end)

    it('advances to Prog 20 after the scene, then leaves the duty', function()
        local p = enterDuty()
        local directorId = watchDuty(p)
        p:driveSignal(winSignal)
        openWinScene(p, directorId)
        assert(progOf(p) == 10, 'Prog waits for the scene')

        p:advanceEvent():expectSucceeded():expectEnd()
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1, 'one objectives line')
        assert(gameMessageCount(p, journalUpdatedText) == 1)
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1, 'the win must unbind once')
        local objectives = messageIndex(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE)
        assert(objectives < messageIndex(p, journalUpdatedText), 'the objectives line precedes the journal line')
        assert(messageIndex(p, journalUpdatedText) < messageIndex(p, bahamut.gameMessage.UNBOUND_FROM_DUTY),
            'the journal line precedes the unbind line')
        p:assertPhase(questId, 2)
        assert(progOf(p) == 20)
        p:assertZone(shroud):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Drg0j1_Battle_Entry')
    end)

    it('wins the live duty ten seconds after the last defeat, in any kill order', function()
        local p = enterDuty()
        -- The content tick waits for the zone-in to complete.
        p.player:completeZoneIn()
        local directorId = watchDuty(p)
        p:tickContentUpdate():drain()
        assert(gameMessageCount(p, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP) == 1, 'the objective line')
        assert(gameMessageCount(p, bahamut.gameMessage.BOUND_BY_DUTY) == 1, 'the bind line')
        for _, member in ipairs({ 112, 110, 113, 111 }) do
            p:damageMob(enemyId(member), 60000)
        end

        for _ = 1, 11 do
            p:tickContentUpdate():drain()
        end

        openWinScene(p, directorId)
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(progOf(p) == 20)
        p:assertZone(shroud):assertPublicArea()
    end)

    it('pays each reward once and completes', function()
        local p = wonDuty()
        playTurnIn(p)
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        assertPaidOnce(p)

        talkTo(p, coerthas, 'Alberic'):expectNoDelegatedEvent('processEventClear')
    end)

    it('starts no second turn-in on a talk during an open scene', function()
        local p = wonDuty()
        talkTo(p, coerthas, 'Alberic'):expectDelegatedEvent('processEventClear')
        talkTo(p, coerthas, 'Alberic'):expectNoDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventKokuti')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        assertPaidOnce(p)
    end)

    for name, learned in pairs({ ['the soul'] = false, ['the soul and the action'] = true }) do
        it('repeats harmlessly after a turn-in cut off after ' .. name, function()
            local p = wonDuty()
            chat(p, '!addkeyitem ' .. soul)
            if learned then
                chat(p, '!addactions drg')
            end

            playTurnIn(p)
            p:assertNoQuest(questId)
            assert(keyItems(p, soul) == 1)
            assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1)
        end)
    end

    it('changes nothing with a full bag', function()
        local p = start(coerthas, 20)
        p:fillBag(bahamut.item.CARBONIZED_MATTER)
        talkTo(p, coerthas, 'Alberic'):expectNoDelegatedEvent('processEventClear'):expectEnd()
        assertUnpaid(p)
    end)

    it('refuses the turn-in on another class', function()
        local p = start(coerthas, 20)
        chat(p, '!setjob pugilist')
        talkTo(p, coerthas, 'Alberic'):expectDelegatedEvent('processEventChuui2')
            :expectNoDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded():expectEnd()
        assertUnpaid(p)
    end)

    it('pays nothing when the class changes during a scene', function()
        local p = start(coerthas, 20)
        talkTo(p, coerthas, 'Alberic'):expectDelegatedEvent('processEventClear')
        chat(p, '!setjob pugilist')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventKokuti')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        assertUnpaid(p)
    end)

    describe('turn-in handler', function()
        -- Runs the Alberic turn-in against recorded calls.
        local function run(overrides)
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            local ops = {}
            local owned = { isValid = function() return true end }
            local player =
            {
                getQuest = function() return owned end,
                getCharVar = function(_, name) return name == progName and 20 or 0 end,
                endEvent = function() ops[#ops + 1] = { 'end' } end,
                learnCommand = function(_, commandId) ops[#ops + 1] = { 'learn', commandId } end,
            }
            quest.meetsLevelRequirement = function() return true end
            quest.delegate = function(_, _, _, eventName, ...) ops[#ops + 1] = { eventName, ... } end
            quest.transition = function(_, _, spec, handle)
                assert(handle == owned, 'the run held before the scenes must settle')
                ops[#ops + 1] = { 'settle', spec.milestone, spec.prog.from, spec.prog.to, spec.complete }
                return 'queued'
            end

            bahamut.questReward = bahamut.questReward or {}
            bahamut.questItems = bahamut.questItems or {}
            local savedCheck = bahamut.questReward.check
            local savedGive = bahamut.questItems.giveRewardKeyItem
            local checked
            bahamut.questReward.check = function(_, rewards)
                checked = rewards
                return overrides.room or bahamut.invError.SUCCESS
            end
            bahamut.questItems.giveRewardKeyItem = function(_, itemId)
                ops[#ops + 1] = { 'soul', itemId }
                return overrides.soul ~= false
            end

            local handler = quest.sections[3][coerthas].Alberic.onTrigger
            local ok, err = pcall(handler, player, {}, owned)
            bahamut.questReward.check = savedCheck
            bahamut.questItems.giveRewardKeyItem = savedGive
            assert(ok, err)
            return ops, checked
        end

        local function names(ops)
            local found = {}
            for index, op in ipairs(ops) do
                found[index] = op[1]
            end

            return table.concat(found, ' ')
        end

        it('plays the scenes, then grants the soul and action before settling', function()
            local ops, checked = run({})
            assert(names(ops) == 'processEventClear processEventKokuti sqrwa end soul learn settle', names(ops))
            assert(ops[2][2] == 2000204)
            local args = { 2661, 1, 1, 7, 9, 10 }
            for index, value in ipairs(args) do
                assert(ops[3][index + 1] == value, 'sqrwa argument ' .. index)
            end

            assert(ops[5][2] == 2000204 and ops[6][2] == 27266)
            assert(ops[7][2] == 'completion:event' and ops[7][3] == 20 and ops[7][4] == 30 and ops[7][5] == true)
            assert(checked.keyItems[1] == 2000204 and checked.items[1].itemId == 3020410)
        end)

        it('changes nothing when the reward does not fit', function()
            local ops = run({ room = bahamut.invError.FULL })
            assert(names(ops) == 'end', names(ops))
        end)

        it('stops before the action when the soul cannot be given', function()
            local ops = run({ soul = false })
            assert(names(ops) == 'processEventClear processEventKokuti sqrwa end soul', names(ops))
        end)
    end)

    it('shows a helper who holds the quest no scene and moves nothing', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local ops = {}
        local held = { isValid = function() return true end }
        local helper =
        {
            getQuest = function() return held end,
            ownsContentArea = function() return false end,
            getCharVar = function() return 10 end,
            endEvent = function() ops[#ops + 1] = 'end' end,
        }
        quest.delegate = function() ops[#ops + 1] = 'scene' end
        quest.transition = function() ops[#ops + 1] = 'transition' end

        local savedDismiss = _G.dismissNowLoadingVeil
        _G.dismissNowLoadingVeil = function() end
        local ok, err = pcall(quest.onEventStarted, helper, {}, 'noticeEvent')
        _G.dismissNowLoadingVeil = savedDismiss
        assert(ok, err)
        assert(table.concat(ops, ' ') == 'end', table.concat(ops, ' '))
    end)

    describe('duty content script', function()
        dofile('scripts/utils/utils.lua')

        local starterId = 0x100
        local helperId = 0x200
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001
        -- The rows of data/zones/east_shroud/mobs.yaml, x then z.
        local posts =
        {
            { 1458.0, -902.0 },
            { 1462.0, -897.0 },
            { 1465.0, -898.0 },
            { 1464.0, -903.0 },
        }
        local hitPoints = { 4920, 2655, 2655, 2655 }

        local function load()
            local rec = { ops = {}, spawns = {}, members = {} }
            local spawned = {}
            local area
            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local row = (#rec.spawns - 1) % #posts + 1
                local mob = { actorId = mobBase + #spawned, hp = hitPoints[row], engaged = false }
                mob.positionX, mob.positionY, mob.positionZ = posts[row][1], 15.5, posts[row][2]
                mob.changeState = function() end
                mob.getHP = function(self) return self.hp end
                mob.getMaxHP = function() return hitPoints[row] end
                mob.isEngaged = function(self) return self.engaged end
                spawned[#spawned + 1] = mob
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
                                    actor.engaged = true
                                    rec.ops[#rec.ops + 1] = { tag = 'engage', actor = actor.actorId, target = target.actorId }
                                end,
                            },
                        }, { __index = bahamut }),
                }, { __index = _G })

            local chunk, err = loadfile(contentPath)
            assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            env.require = function(name)
                assert(name == 'globals/simple_quest_duty')
                local duty = assert(loadfile('scripts/globals/simple_quest_duty.lua'))
                setfenv(duty, env)
                return duty()
            end
            local content = chunk()

            local starter = { actorId = starterId, dead = false, privateArea = nil, prog = 10, event = '' }
            starter.positionX, starter.positionY, starter.positionZ = 1483.93, 15.5, -895.23
            starter.isDead = function(self) return self.dead end
            starter.raise = function(self)
                self.dead = false
                rec.ops[#rec.ops + 1] = { tag = 'raise' }
            end
            starter.getEventName = function(self) return self.event end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getCharVar = function(self) return self.prog end
            starter.getPos = function(self) return { [0] = self.positionX, [1] = self.positionY, [2] = self.positionZ } end
            starter.run = { valid = true, isValid = function(self) return self.valid end }
            starter.getQuest = function(self, id)
                return id == questId and self.run.valid and self.run or nil
            end
            starter.getActorInInstance = function(_, actorId)
                return spawned[actorId - mobBase + 1]
            end
            starter.sendUserData = function(_, _, _, _, id)
                rec.ops[#rec.ops + 1] = { tag = 'toast', id = id }
            end

            local director = {}
            director.addMember = function(_, member) rec.members[#rec.members + 1] = member end
            director.startContentGroup = function() rec.ops[#rec.ops + 1] = { tag = 'group' } end

            area = { contentAreaId = 1, runId = 1, players = { starter }, mobs = {} }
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
            area.sendGameMessage = function(_, _, id, _, param, count)
                rec.ops[#rec.ops + 1] = { tag = 'msg', id = id, param = param, count = count }
            end
            area.setQuestPhase = function(_, questActorId, phase)
                rec.ops[#rec.ops + 1] = { tag = 'phase', questActorId = questActorId, phase = phase }
            end
            area.contentFinished = function() rec.ops[#rec.ops + 1] = { tag = 'finished' } end

            content.onCreate(starter, area, director)
            starter.privateArea = { name = contentName, type = 1 }

            local w = { rec = rec, area = area, starter = starter, director = director, content = content }
            w.tick = function(count)
                for _ = 1, count or 1 do
                    content.onUpdate(starter, area)
                end
            end
            w.addHelper = function()
                local helper = { actorId = helperId, dead = false }
                helper.positionX, helper.positionY, helper.positionZ = 1486.0, 15.5, -895.0
                area.players[#area.players + 1] = helper
                return helper
            end
            w.kill = function(index)
                local mob = spawned[index]
                mob.hp = 0
                for position, live in ipairs(area.mobs) do
                    if live == mob then
                        table.remove(area.mobs, position)
                        break
                    end
                end
            end
            w.killAll = function()
                for index = 1, 4 do
                    w.kill(index)
                end
            end
            w.mob = function(index) return spawned[index] end
            return w
        end

        local function tagged(w, tag)
            local found = {}
            for _, op in ipairs(w.rec.ops) do
                if op.tag == tag then
                    found[#found + 1] = op
                end
            end

            return found
        end

        local function lines(w, textId)
            local count = 0
            for _, op in ipairs(tagged(w, 'msg')) do
                if op.id == textId then
                    count = count + 1
                end
            end

            return count
        end

        local function assertFailed(w, ejected)
            local phases = tagged(w, 'phase')
            assert(#phases == 1 and phases[1].phase == 1 and
                phases[1].questActorId == bahamut.actorId.QUEST_MASK + questId,
                'a failure restores the duty step once')
            assert(w.starter.prog == 10, 'a failure keeps Prog')
            assert(lines(w, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
            assert(#tagged(w, 'finished') == 1)
            assert(#tagged(w, 'eject') == (ejected and 1 or 0))
            assert(#tagged(w, 'signal') == 0, 'a failure never raises the win')
        end

        it('spawns one ironshell and three crabfishers', function()
            local w = load()
            local spawnIds = bahamut.battleNpcSpawn.EAST_SHROUD
            assert(#w.rec.spawns == 4)
            assert(w.rec.spawns[1] == spawnIds.IRONSHELL_1 and w.rec.spawns[2] == spawnIds.CRABFISHER_1 and
                w.rec.spawns[3] == spawnIds.CRABFISHER_2 and w.rec.spawns[4] == spawnIds.CRABFISHER_3)
            assert(#w.rec.members == 6 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#tagged(w, 'group') == 1)
        end)

        it('sends the objective and bind lines, then the timer five seconds later', function()
            local w = load()
            w.tick()
            local messages = tagged(w, 'msg')
            assert(#messages == 2)
            assert(messages[1].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[1].param == bahamut.displayName.IRONSHELL and messages[1].count == 4)
            assert(messages[2].id == bahamut.gameMessage.BOUND_BY_DUTY)

            w.tick(4)
            assert(lines(w, bahamut.gameMessage.TIME_REMAINING) == 0)
            w.tick()
            messages = tagged(w, 'msg')
            assert(#messages == 3 and messages[3].id == bahamut.gameMessage.TIME_REMAINING and
                messages[3].param == 30)

            local toasts = tagged(w, 'toast')
            assert(#toasts == 2 and toasts[1].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                toasts[2].id == bahamut.gameMessage.TIME_REMAINING)
        end)

        it('stands idle until one is hit, then all four engage', function()
            local w = load()
            w.tick(10)
            assert(#tagged(w, 'engage') == 0)
            w.mob(3).hp = 2600
            w.tick()
            local engages = tagged(w, 'engage')
            assert(#engages == 4, 'the whole group answers the first hit')
            for _, engage in ipairs(engages) do
                assert(engage.target == starterId)
            end

            w.tick(3)
            assert(#tagged(w, 'engage') == 4, 'an engaged enemy is left alone')
        end)

        it('engages all four when a participant comes within 15 units of one', function()
            local w = load()
            w.starter.positionX, w.starter.positionZ = 1481.0, -898.0
            w.tick(3)
            assert(#tagged(w, 'engage') == 0, '16 units from the nearest stays idle')
            w.starter.positionX = 1479.9
            w.tick()
            assert(#tagged(w, 'engage') == 4)

            local other = load()
            local helper = other.addHelper()
            other.tick()
            assert(#tagged(other, 'engage') == 0)
            helper.positionX, helper.positionZ = 1470.0, -897.0
            other.tick()
            assert(#tagged(other, 'engage') == 4)
        end)

        it('wins only when all four are down, ten seconds later', function()
            local w = load()
            w.tick()
            for _, index in ipairs({ 4, 1, 3 }) do
                w.kill(index)
            end

            w.tick(20)
            assert(#tagged(w, 'signal') == 0, 'three deaths do not win')
            w.kill(2)
            w.tick(10)
            assert(#tagged(w, 'signal') == 0, 'the win waits for the settle delay')
            w.tick()
            local signals = tagged(w, 'signal')
            assert(#signals == 1 and signals[1].name == winSignal)

            w.starter.dead = true
            w.tick()
            assert(#tagged(w, 'raise') == 1, 'a starter down at the win is raised')
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0, 'a won fight does not fail')
        end)

        it('raises a starter down when a helper lands the last kill', function()
            local w = load()
            w.addHelper()
            w.tick()
            w.starter.dead = true
            w.killAll()
            w.tick(11)
            assert(#tagged(w, 'raise') == 1 and not w.starter.dead)
            assert(#tagged(w, 'signal') >= 1 and #tagged(w, 'finished') == 0)
        end)

        it('keeps a win landed at 1795 seconds past the time limit', function()
            local w = load()
            w.tick(1794)
            w.killAll()
            w.tick(30)
            assert(#tagged(w, 'signal') >= 1, 'the win is raised past the limit')
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0 and #tagged(w, 'eject') == 0)
        end)

        it('counts a last kill over a knockout and the limit in the same tick', function()
            local w = load()
            w.tick(30 * 60 - 1)
            w.killAll()
            w.starter.dead = true
            w.tick(20)
            assert(#tagged(w, 'signal') >= 1)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0)
        end)

        it('keeps an open scene past the win deadline', function()
            local w = load()
            w.tick()
            w.killAll()
            w.tick(11)
            w.starter.event = 'noticeEvent'
            w.tick(300)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0)
        end)

        it('fails a win that the quest never closes', function()
            local w = load()
            w.tick()
            w.killAll()
            w.tick(11)
            assert(#tagged(w, 'signal') == 1)
            w.tick(59)
            assert(#tagged(w, 'finished') == 0)
            w.tick(2)
            local phases = tagged(w, 'phase')
            assert(#phases == 1 and phases[1].phase == 1, 'the duty step is restored for a retry')
            assert(#tagged(w, 'finished') == 1 and #tagged(w, 'eject') == 1)
        end)

        it('goes on while a helper stands, and sends the enemies at the helper', function()
            local w = load()
            local helper = w.addHelper()
            w.mob(1).engaged = true
            w.tick()
            w.starter.dead = true
            for index = 1, 4 do
                w.mob(index).engaged = false
            end

            w.tick()
            local engages = tagged(w, 'engage')
            assert(engages[#engages].target == helperId)
            assert(#tagged(w, 'finished') == 0)

            helper.dead = true
            w.tick()
            assertFailed(w, false)
        end)

        it('fails a lone knockout without an eject', function()
            local w = load()
            w.tick()
            w.starter.dead = true
            w.tick(2)
            assertFailed(w, false)
        end)

        it('ejects outside the entry circle when the clock runs out', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#tagged(w, 'phase') == 0)
            w.tick(2)
            assertFailed(w, true)
            local eject = tagged(w, 'eject')[1]
            assert((eject.x - 1483.93) ^ 2 + (eject.z - -895.23) ^ 2 > 36, 'the failure spot must not re-arm the entry')
        end)

        it('warns and then fails an owner who leaves the fight', function()
            local w = load()
            w.tick()
            w.starter.positionZ = -800
            w.tick()
            assert(lines(w, bahamut.gameMessage.LEAVING_INSTANCE) == 1 and #tagged(w, 'finished') == 0)
            w.tick(10)
            assertFailed(w, true)
        end)

        it('closes on abandonment without a phase write', function()
            local w = load()
            w.tick()
            w.starter.run.valid = false
            w.starter.prog = 0
            w.tick(3)
            assert(#tagged(w, 'phase') == 0 and #tagged(w, 'finished') == 1 and #tagged(w, 'eject') == 1)
        end)

        it('fails once on abort', function()
            local w = load()
            w.tick()
            w.content.onAbort(w.starter, w.area, w.director)
            w.content.onAbort(w.starter, w.area, w.director)
            assertFailed(w, true)
        end)

        it('spawns four again on the attempt after a failure', function()
            local w = load()
            w.tick()
            w.content.onAbort(w.starter, w.area, w.director)

            w.area.runId = 2
            w.area.mobs = {}
            w.content.onCreate(w.starter, w.area, w.director)
            assert(#w.rec.spawns == 8)
            for index = 1, 4 do
                assert(w.rec.spawns[index + 4] == w.rec.spawns[index])
            end

            assert(#w.area.mobs == 4 and w.starter.prog == 10)
        end)

        it('finishes without touching an owner who left', function()
            local w = load()
            w.tick()
            w.starter.privateArea = nil
            w.tick(2)
            assert(#tagged(w, 'finished') == 1 and #tagged(w, 'phase') == 0 and #tagged(w, 'eject') == 0)
        end)
    end)
end)
