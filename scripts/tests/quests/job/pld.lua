-----------------------------------
-- Spec: Paladin job quests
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

describe('Paladin\'s Pledge', function()
    local questId = bahamut.quest.job.paladin.PALADINS_PLEDGE
    local questPath = 'scripts/quests/job/pld/01_Paladins_Pledge.lua'
    local contentPath = 'scripts/instances/quests/Western_Thanalan/Paladins_Pledge.lua'
    local contentName = 'SimpleContentPld0j101'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorPld0j101'
    local winSignal = 'pld0j1WanderersDefeated'
    -- Both Ul'dah NPCs stand in zone 209, and the routes register on the city.
    local uldah = bahamut.zone.ULDAH_209
    local city = bahamut.zone.ULDAH
    local thanalan = bahamut.zone.WESTERN_THANALAN
    local soul = bahamut.item.SOUL_OF_THE_PALADIN
    local hymn = bahamut.item.THE_KEEPERS_HYMN
    local crystal = bahamut.item.ENGRAVED_CRYSTAL
    local progName = 'Quest[' .. questId .. ']Prog'
    local allBark = bahamut.quest.class.gladiator.ALL_BARK_AND_NO_BITE
    -- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
    local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
    local questCompleteText = 25086
    local journalUpdatedText = 25116
    local publicItemText = 25117

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- The harness seeds one class level, so the Conjurer level comes from the GM commands.
    local function start(zoneId, prog, opts)
        opts = opts or {}
        local quests = opts.quests or {}
        if prog ~= nil then
            local journal = { [0] = 0, [10] = 1, [20] = 2 }
            quests[#quests + 1] = { id = questId, phase = journal[prog] }
        end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = bahamut.classId.GLA,
                level = opts.gladiator or 30,
                quests = quests,
                completed = opts.completed,
                gmLevel = 4,
            })
        if prog ~= nil then
            p.player:seedCharVar(progName, prog)
        end

        chat(p, '!setjob conjurer')
        chat(p, '!setplayerlevel ' .. (opts.conjurer or 15))
        chat(p, '!setjob gladiator')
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
        return p:trigger(actorIn(p, thanalan, 'Pld0j1_Battle_Entry'), 'pushDefault', 'push'):expectSucceeded()
    end

    -- Answers the topic list with (nav 0, row).
    local function chooseTopicRow(p, row)
        p.last = p.player:updateEvent(nil, nil, { 0x00, 0, 0, 0, 0, 0x00, 0, 0, 0, row })
        return p:expectSucceeded()
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
    end

    local function keyItems(p, itemId)
        return p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, itemId)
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

    local function enterDuty()
        local p = start(thanalan, 10)
        pushEntry(p):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded()
        p:assertZone(thanalan):assertPrivateArea(contentName, 1)
        return p
    end

    -- Content member 0x40000 + the member numbers 122 to 125 of the four spawn rows.
    local function enemyId(member)
        return 1073741824 + thanalan * 524288 + 0x40000 + member
    end

    local function watchDuty(p)
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)
        return directorId
    end

    -- From the signal to the scene, held open.
    local function playWinScene(p, directorId)
        p:assertWaitTime(4)
        p:advanceTime(4):expectSucceeded()
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('processEvent010')
            :expectNoDelegatedEvent('processEvent015')
    end

    local function assertWon(p)
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1, 'the win must unbind once')
        assert(gameMessageCount(p, journalUpdatedText) == 1)
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0,
            'the duty tick already sent the objectives line')
        assert(gameMessageCount(p, publicItemText) == 0, 'the scene shows the crystal')
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0)
        p:assertPhase(questId, 2)
        assert(progOf(p) == 20)
        assert(keyItems(p, crystal) == 1, 'one Engraved Crystal')
        p:assertZone(thanalan):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Pld0j1_Battle_Entry')
    end

    -- Settlement reads the stored Prog, which a seeded var does not write.
    local function wonInCity()
        local p = enterDuty()
        local directorId = watchDuty(p)
        p:driveSignal(winSignal)
        playWinScene(p, directorId)
        p:advanceEvent():expectSucceeded():expectEnd()
        -- The warp out of the duty holds commands until its zone-in completes.
        p.player:completeZoneIn()
        chat(p, '!zone ' .. uldah)
        p.player:completeZoneIn()
        return p
    end

    local function playTurnIn(p)
        talkTo(p, uldah, 'Jenlyns'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventKokuti')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
    end

    local function assertPaidOnce(p)
        p:assertNoQuest(questId)
        assert(keyItems(p, soul) == 1, 'one Soul of the Paladin')
        assert(keyItems(p, crystal) == 0, 'the settlement takes the crystal')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1, 'one Keeper\'s Hymn')
        chat(p, '!addactions pld')
        assert(hasChat(p, '; 1 already known.'), 'Cover should be learned once')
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
        assert(#reward.consume == 1 and reward.consume[1].itemId == 11000558 and reward.consume[1].quantity == 1 and
            reward.consume[1].package == bahamut.inventoryLocation.KEYITEMS)
        assert(quest.rewards['command:learned'].commands[1] == 27146)
        assert(quest.canCompleteQuest() == false, 'the engine must not repeat the objectives line')
        local area = quest.contentAreas.wanderers
        assert(area.content == contentName and area.actor == 'Pld0j101' and area.contentZoneId == thanalan and
            area.maxPartySize == 4)
        assert(quest.phases[0].markers[1] == 11224001)
        assert(quest.phases[1].markers[1] == 11224002)
        assert(quest.phases[2].markers[1] == 11224003)
        local trigger = quest.phases[1].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == 'Pld0j1_Battle_Entry')
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(bahamut.instance.lookup[contentName] == 'Western_Thanalan/Paladins_Pledge')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('offers at Lulutsu and accepts into Prog 0', function()
        local p = start(uldah, nil)
        talkTo(p, uldah, 'Lulutsu'):expectDelegatedEvent('processEventLULUTSUStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.JENLYNS, bahamut.questIcon.MAP)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = start(uldah, nil)
        talkTo(p, uldah, 'Lulutsu'):expectDelegatedEvent('processEventLULUTSUStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    for label, levels in pairs({ ['Gladiator 30'] = { gladiator = 29 }, ['Conjurer 15'] = { conjurer = 14 } }) do
        it('does not offer below ' .. label, function()
            local p = start(uldah, nil, levels)
            talkTo(p, uldah, 'Lulutsu'):expectDelegatedEvent('defaultTalkWithLulutsu_001')
                :expectNoDelegatedEvent('processEventLULUTSUStart')
                :expectNoDelegatedEvent('processEventChuui')
            p:assertNoQuest(questId)
        end)
    end

    it('refuses the offer while Gladiator is not the active class', function()
        local p = start(uldah, nil)
        chat(p, '!setjob conjurer')
        talkTo(p, uldah, 'Lulutsu'):expectDelegatedEvent('processEventChuui')
            :expectNoDelegatedEvent('processEventLULUTSUStart')
            :expectNoDelegatedEvent('defaultTalkWithLulutsu_001')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('lists the job offer beside a gladiator offer', function()
        local p = start(uldah, nil, { completed = { bahamut.quest.mainScenario.CALAMITY_COMETH } })
        talkTo(p, uldah, 'Lulutsu'):expectEventFn('switchEvent')
        -- Offers list by quest id, so All Bark is row 1 and the job quest row 2.
        chooseTopicRow(p, 2):expectDelegatedEvent('processEventLULUTSUStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertNoQuest(allBark)
    end)

    it('lists its reminder beside a gladiator offer without tying', function()
        local p = start(uldah, 0, { completed = { bahamut.quest.mainScenario.CALAMITY_COMETH } })
        talkTo(p, uldah, 'Lulutsu'):expectEventFn('switchEvent')
        -- A held quest's row comes before an offer's.
        chooseTopicRow(p, 1):expectDelegatedEvent('processEvent055')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 0)
    end)

    it('keeps a gladiator offer\'s marker on Lulutsu while its reminder is held', function()
        -- Stands on her spawn row, so the login zone-in spawns her.
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                zoneId = uldah,
                x = -193.460,
                y = 195.050,
                z = 183.650,
                mainSkill = bahamut.classId.GLA,
                level = 30,
                quests = { { id = questId, phase = 0 } },
                completed = { bahamut.quest.mainScenario.CALAMITY_COMETH },
            })
        assert(player:login().succeeded)
        local result = player:completeZoneIn()
        assert(result.succeeded, result.errorName)

        -- The quest's own unmarked row clears her first, then the spawn hook marks her.
        local lulutsu = app:scriptActorId(uldah, 'Lulutsu')
        local icon
        for index = 1, #result.clientSends do
            local packet = result.clientSends[index]
            if packet.opcode == 0x00E3 and packet.sourceId == lulutsu then
                icon = packet.payload[1]
            end
        end

        assert(icon == bahamut.questGraphic.AVAILABLE, 'the offer marker is missing, got ' .. tostring(icon))
    end)

    for _, prog in ipairs({ 0, 10, 20 }) do
        it('repeats Lulutsu\'s reminder at Prog ' .. prog, function()
            local p = start(uldah, prog)
            talkTo(p, uldah, 'Lulutsu'):expectDelegatedEvent('processEvent055')
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == prog)
        end)
    end

    it('briefs at Jenlyns and arms the duty entry', function()
        local p = start(uldah, 0)
        talkTo(p, uldah, 'Jenlyns'):expectDelegatedEvent('processEvent082')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, 'Pld0j1_Battle_Entry')

        talkTo(p, uldah, 'Jenlyns'):expectDelegatedEvent('processEvent083')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    it('stays outside when the join ask is declined', function()
        local p = start(thanalan, 10)
        pushEntry(p):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded()
        p:assertZone(thanalan):assertPublicArea()
        assert(progOf(p) == 10)
    end)

    it('enters the duty with the four enemies', function()
        local p = enterDuty()
        assert(p:findDirector(directorPath) ~= 0, 'the duty director should be the content area\'s own')
        local spawned = {}
        for index = 1, #p.last.zoneInClientSends do
            local packet = p.last.zoneInClientSends[index]
            if packet.opcode == 0x00CA then
                spawned[packet.sourceId] = true
            end
        end

        for member = 122, 125 do
            assert(spawned[enemyId(member)], 'the zone-in must spawn member ' .. member)
        end
    end)

    it('advances to Prog 20 and returns to the desert after the scene', function()
        local p = enterDuty()
        local directorId = watchDuty(p)
        p:driveSignal(winSignal)
        playWinScene(p, directorId)
        assert(progOf(p) == 10, 'Prog waits for the scene')
        assert(keyItems(p, crystal) == 0)

        p:advanceEvent():expectSucceeded():expectEnd()
        assertWon(p)
    end)

    it('wins the live duty from the last defeat, whichever enemy falls last', function()
        local p = enterDuty()
        local directorId = watchDuty(p)
        -- The content tick waits for the zone-in to complete.
        p.player:completeZoneIn()
        p:tickContentUpdate():drain()
        assert(gameMessageCount(p, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP) == 1, 'the objective line')
        assert(gameMessageCount(p, bahamut.gameMessage.BOUND_BY_DUTY) == 1, 'the bind line')
        for _, member in ipairs({ 124, 122, 125, 123 }) do
            p:damageMob(enemyId(member), 60000)
        end

        for _ = 1, 8 do
            p:tickContentUpdate():drain()
            p:assertWaitSignal(winSignal)
        end

        p:tickContentUpdate():drain()
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1,
            'one objectives line with the signal')
        playWinScene(p, directorId)
        p:advanceEvent():expectSucceeded():expectEnd()
        assertWon(p)
    end)

    it('pays each reward once and completes', function()
        local p = wonInCity()
        assert(keyItems(p, crystal) == 1)
        playTurnIn(p)
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0)
        assertPaidOnce(p)

        talkTo(p, uldah, 'Jenlyns'):expectNoDelegatedEvent('processEvent020')
    end)

    it('hands back a lost crystal before the scene', function()
        local p = start(uldah, 20)
        assert(keyItems(p, crystal) == 0)
        talkTo(p, uldah, 'Jenlyns'):expectDelegatedEvent('processEvent020')
        assert(keyItems(p, crystal) == 1, 'the settlement needs it to take')
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'and it comes back silently')
    end)

    for label, learned in pairs({ ['the soul'] = false, ['the soul and Cover'] = true }) do
        it('completes a turn-in cut off after granting ' .. label, function()
            local p = wonInCity()
            chat(p, '!addkeyitem ' .. soul)
            if learned then
                chat(p, '!addactions pld')
            end

            playTurnIn(p)
            p:assertNoQuest(questId)
            assert(keyItems(p, soul) == 1 and keyItems(p, crystal) == 0)
            assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1)
        end)
    end

    it('changes nothing with a full bag', function()
        local p = start(uldah, 20)
        p:fillBag(bahamut.item.CARBONIZED_MATTER)
        talkTo(p, uldah, 'Jenlyns'):expectNoDelegatedEvent('processEvent020'):expectEnd()
        assertUnpaid(p)
        assert(keyItems(p, crystal) == 0, 'no scene, no reissue')
    end)

    it('refuses the turn-in on another class', function()
        local p = start(uldah, 20)
        chat(p, '!setjob conjurer')
        talkTo(p, uldah, 'Jenlyns'):expectDelegatedEvent('processEventChuui2')
            :expectNoDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd()
        assertUnpaid(p)
    end)

    it('pays nothing when the class changes during a scene', function()
        local p = start(uldah, 20)
        talkTo(p, uldah, 'Jenlyns'):expectDelegatedEvent('processEvent020')
        chat(p, '!setjob conjurer')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventKokuti')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        assertUnpaid(p)
    end)

    describe('handlers', function()
        local function names(ops)
            local found = {}
            for index, op in ipairs(ops) do
                found[index] = op[1]
            end

            return table.concat(found, ' ')
        end

        -- Runs the Jenlyns turn-in against recorded calls.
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
            local savedHold = bahamut.questItems.holdKeyItem
            local checked
            bahamut.questReward.check = function(_, rewards)
                checked = rewards
                return overrides.room or bahamut.invError.SUCCESS
            end
            bahamut.questItems.giveRewardKeyItem = function(_, itemId)
                ops[#ops + 1] = { 'soul', itemId }
                return overrides.soul ~= false
            end
            bahamut.questItems.holdKeyItem = function(_, itemId)
                ops[#ops + 1] = { 'hold', itemId }
                return true
            end

            local handler = quest.sections[4][city].Jenlyns.onTrigger
            local ok, err = pcall(handler, player, {}, owned)
            bahamut.questReward.check = savedCheck
            bahamut.questItems.giveRewardKeyItem = savedGive
            bahamut.questItems.holdKeyItem = savedHold
            assert(ok, err)
            return ops, checked
        end

        it('plays the scenes, then grants the soul and action before settling', function()
            local ops, checked = run({})
            assert(names(ops) == 'hold processEvent020 processEventKokuti sqrwa end soul learn settle', names(ops))
            assert(ops[1][2] == 11000558)
            assert(ops[3][2] == 2000201, 'the job widget reads the soul')
            local args = { 2661, 1, 1, 7, 9, 10 }
            for index, value in ipairs(args) do
                assert(ops[4][index + 1] == value, 'sqrwa argument ' .. index)
            end

            assert(ops[6][2] == 2000201 and ops[7][2] == 27146)
            assert(ops[8][2] == 'completion:event' and ops[8][3] == 20 and ops[8][4] == 30 and ops[8][5] == true)
            assert(checked.keyItems[1] == 2000201 and checked.keyItems[2] == 11000558)
            assert(checked.items[1].itemId == 3020410)
        end)

        it('changes nothing when the reward does not fit', function()
            local ops = run({ room = bahamut.invError.FULL })
            assert(names(ops) == 'end', names(ops))
        end)

        it('stops before the action when the soul cannot be given', function()
            local ops = run({ soul = false })
            assert(names(ops) == 'hold processEvent020 processEventKokuti sqrwa end soul', names(ops))
        end)

        it('ends the event of a member who does not hold the quest', function()
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            local ended = 0
            quest.onEventStarted(
                {
                    getQuest = function() return nil end,
                    endEvent = function() ended = ended + 1 end,
                }, {}, 'noticeEvent')
            assert(ended == 1)
        end)

        it('drops the crystal when the quest is abandoned', function()
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            bahamut.questItems = bahamut.questItems or {}
            local saved = bahamut.questItems.removeKeyItems
            local removed
            bahamut.questItems.removeKeyItems = function(_, itemIds) removed = itemIds end
            quest.clearFlags = function() end
            local ok, err = pcall(quest.onAbandonQuest, {}, {})
            bahamut.questItems.removeKeyItems = saved
            assert(ok, err)
            assert(#removed == 1 and removed[1] == crystal)
        end)
    end)

    describe('duty content script', function()
        local starterId = 0x100
        local helperId = 0x200
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001
        local dutyHp = 3830

        local function newActor(rec, actorId)
            local actor = { actorId = actorId, dead = false }
            actor.isDead = function(self) return self.dead end
            actor.raise = function(self)
                self.dead = false
                rec.ops[#rec.ops + 1] = { tag = 'raise', actor = self.actorId }
            end
            return actor
        end

        local function load()
            local rec = { ops = {}, spawns = {}, members = {} }
            local spawned = {}
            local area
            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local mob = { actorId = mobBase + #spawned, hp = dutyHp, engaged = false }
                mob.changeState = function() end
                mob.getHP = function(self) return self.hp end
                mob.getMaxHP = function() return dutyHp end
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
            local content = chunk()

            local starter = newActor(rec, starterId)
            starter.privateArea, starter.prog, starter.x, starter.z = nil, 10, -1800.8, 0.82
            starter.sendUserData = function(self, kind, _, _, textId, ...)
                if kind == 'attention' then
                    rec.ops[#rec.ops + 1] = { tag = 'notice', id = textId, actor = self.actorId, args = { ... } }
                end
            end
            starter.sendGameMessage = function(self, _, textId)
                rec.ops[#rec.ops + 1] = { tag = 'log', id = textId, actor = self.actorId }
            end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getCharVar = function(self) return self.prog end
            starter.getPos = function(self) return { [0] = self.x, [1] = 72.259, [2] = self.z } end
            starter.run = { valid = true, isValid = function(self) return self.valid end }
            starter.getQuest = function(self, id)
                return id == questId and self.run.valid and self.run or nil
            end
            starter.getActorInInstance = function(_, actorId)
                return spawned[actorId - mobBase + 1]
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
            area.sendGameMessage = function(_, _, id, _, param)
                rec.ops[#rec.ops + 1] = { tag = 'msg', id = id, param = param }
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
                local helper = newActor(rec, helperId)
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

        local function withId(w, tag, textId)
            local found = {}
            for _, op in ipairs(tagged(w, tag)) do
                if op.id == textId then
                    found[#found + 1] = op
                end
            end

            return found
        end

        local function assertFailed(w, ejected)
            local phases = tagged(w, 'phase')
            assert(#phases == 1 and phases[1].phase == 1 and
                phases[1].questActorId == bahamut.actorId.QUEST_MASK + questId,
                'a failure restores the duty step once')
            assert(#withId(w, 'msg', bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
            assert(#tagged(w, 'finished') == 1)
            assert(#tagged(w, 'eject') == (ejected and 1 or 0))
            assert(#tagged(w, 'signal') == 0, 'a failure never raises the win')
        end

        -- A won run goes on to its signal and stays open for the scene.
        local function assertStillWon(w)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0 and #tagged(w, 'eject') == 0,
                'a won fight does not fail')
            assert(#tagged(w, 'signal') >= 1)
        end

        it('spawns one of each enemy and sends the entry lines', function()
            local w = load()
            local spawnIds = bahamut.battleNpcSpawn.WESTERN_THANALAN
            assert(#w.rec.spawns == 4)
            assert(w.rec.spawns[1] == spawnIds.WANDERING_MAGE_1 and w.rec.spawns[2] == spawnIds.WANDERING_WISP_1 and
                w.rec.spawns[3] == spawnIds.WANDERING_SOLDIER_1 and w.rec.spawns[4] == spawnIds.WANDERING_BOGY_1)
            assert(#w.rec.members == 6 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#tagged(w, 'group') == 1)

            w.tick()
            local objective = withId(w, 'notice', bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP)
            assert(#objective == 1 and objective[1].actor == starterId and
                objective[1].args[1] == bahamut.displayName.WANDERING_MAGE and objective[1].args[2] == 4)
            assert(#withId(w, 'msg', bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP) == 1, 'every log gets the objective')
            assert(#withId(w, 'msg', bahamut.gameMessage.BOUND_BY_DUTY) == 1)
            assert(#withId(w, 'notice', bahamut.gameMessage.TIME_REMAINING) == 0, 'the timer line follows')
            w.tick(5)
            local timer = withId(w, 'notice', bahamut.gameMessage.TIME_REMAINING)
            assert(#timer == 1 and timer[1].args[1] == 30)
            w.tick(5)
            assert(#withId(w, 'notice', bahamut.gameMessage.TIME_REMAINING) == 1)
        end)

        it('stands idle until one is hit, then all four engage', function()
            local w = load()
            w.tick(10)
            assert(#tagged(w, 'engage') == 0)
            w.mob(3).hp = 2900
            w.tick()
            local engages = tagged(w, 'engage')
            assert(#engages == 4, 'the whole group answers the first hit')
            for _, engage in ipairs(engages) do
                assert(engage.target == starterId)
            end

            w.tick(3)
            assert(#tagged(w, 'engage') == 4, 'an engaged enemy is left alone')
        end)

        it('wins in any order, and only when all four are down', function()
            for _, order in ipairs({ { 1, 2, 3, 4 }, { 4, 3, 2, 1 }, { 2, 4, 1, 3 } }) do
                local w = load()
                w.tick()
                for index = 1, 3 do
                    w.kill(order[index])
                end

                w.tick(20)
                assert(#tagged(w, 'signal') == 0, 'three deaths do not win')
                assert(#withId(w, 'notice', bahamut.gameMessage.OBTAIN_ITEM) == 0)
                w.kill(order[4])
                w.tick()
                local ashes = withId(w, 'notice', bahamut.gameMessage.OBTAIN_ITEM)
                assert(#ashes == 1 and ashes[1].actor == starterId and ashes[1].args[1] == 11000559 and
                    ashes[1].args[2] == 4)
                w.tick(7)
                assert(#tagged(w, 'signal') == 0, 'the win waits for the objectives line')
                w.tick()
                local signals = tagged(w, 'signal')
                assert(#signals == 1 and signals[1].name == winSignal)
                local complete = withId(w, 'notice', bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE)
                assert(#complete == 1 and complete[1].actor == starterId and complete[1].args[1] == questId)
                w.tick(20)
                assert(#withId(w, 'notice', bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1)
                assert(#withId(w, 'notice', bahamut.gameMessage.OBTAIN_ITEM) == 1)
            end
        end)

        it('sends each toast ahead of its log line', function()
            local w = load()
            w.tick()
            w.killAll()
            w.tick(9)
            for _, id in ipairs(
                {
                    bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP,
                    bahamut.gameMessage.OBTAIN_ITEM,
                    bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
                }) do
                local tags = {}
                for _, op in ipairs(w.rec.ops) do
                    if op.id == id then
                        tags[#tags + 1] = op.tag
                    end
                end

                assert(#tags == 2 and tags[1] == 'notice' and (tags[2] == 'log' or tags[2] == 'msg'),
                    'row ' .. id .. ' must toast, then log')
            end
        end)

        it('fails a won run that the quest never closes', function()
            local w = load()
            w.tick()
            w.killAll()
            w.tick(9)
            assert(#tagged(w, 'signal') == 1)
            w.tick(599)
            assert(#tagged(w, 'finished') == 0, 'the scene keeps its time')
            w.tick()
            assert(#tagged(w, 'finished') == 1 and #tagged(w, 'eject') == 1)
            local phases = tagged(w, 'phase')
            assert(#phases == 1 and phases[1].phase == 1)
        end)

        it('does not time out after the last defeat', function()
            local w = load()
            w.tick(30 * 60 - 3)
            w.killAll()
            w.tick(60)
            assertStillWon(w)
        end)

        it('takes a last defeat on the limit tick as a win', function()
            local w = load()
            w.tick(30 * 60 - 1)
            w.killAll()
            w.tick(20)
            assertStillWon(w)
        end)

        it('does not fail a won run for the leash', function()
            local w = load()
            w.tick()
            w.killAll()
            w.tick()
            w.starter.z = 500
            w.tick(20)
            assert(#withId(w, 'msg', bahamut.gameMessage.LEAVING_INSTANCE) == 0)
            assertStillWon(w)
        end)

        it('takes a lone knockout on the last defeat tick as a win', function()
            local w = load()
            w.tick()
            w.starter.dead = true
            w.killAll()
            w.tick()
            assert(not w.starter.dead, 'the starter is raised for the scene')
            w.tick(20)
            assertStillWon(w)
        end)

        it('does not fail a won run for a later knockout', function()
            local w = load()
            w.tick()
            w.killAll()
            w.tick()
            w.starter.dead = true
            w.tick(20)
            assert(not w.starter.dead)
            assertStillWon(w)
        end)

        it('raises a starter who is down at the win', function()
            local w = load()
            w.addHelper()
            w.tick()
            w.starter.dead = true
            w.tick()
            assert(#tagged(w, 'raise') == 0, 'no raise while the fight goes on')
            w.killAll()
            w.tick()
            local raised = tagged(w, 'raise')
            assert(#raised == 1 and raised[1].actor == starterId and not w.starter.dead)
            w.tick(20)
            assert(#tagged(w, 'raise') == 1)
            assertStillWon(w)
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
            assert((eject.x - -1800.8) ^ 2 + (eject.z - 0.82) ^ 2 > 36, 'the failure spot must not re-arm the entry')
        end)

        it('warns and then fails an owner who leaves the fight', function()
            local w = load()
            w.tick()
            w.starter.z = 200
            w.tick()
            assert(#withId(w, 'msg', bahamut.gameMessage.LEAVING_INSTANCE) == 1 and #tagged(w, 'finished') == 0)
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

        it('spawns four fresh on the attempt after a failure', function()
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
