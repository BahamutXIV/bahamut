-----------------------------------
-- Spec: Warrior job quests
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
dofile('scripts/enum/bnpc_class.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/tests/helpers/job_hunt.lua')

describe('Pride and Duty', function()
    local questId = bahamut.quest.job.warrior.PRIDE_AND_DUTY_WILL_TAKE_YOU_FROM_THE_MOUNTAIN
    local questPath = 'scripts/quests/job/war/01_Pride_and_Duty_Will_Take_You_from_the_Mountain.lua'
    local contentPath = 'scripts/instances/quests/Western_Thanalan/Pride_and_Duty.lua'
    local contentName = 'SimpleContentWar0j101'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorWar0j101'
    local winSignal = 'war0j1AntlingsDefeated'
    local limsa = bahamut.zone.LIMSA_LOMINSA_230
    local thanalan = bahamut.zone.WESTERN_THANALAN
    local soul = bahamut.item.SOUL_OF_THE_WARRIOR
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

    -- The harness seeds one class level, so the Marauder level comes from the GM commands.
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
                mainSkill = bahamut.classId.GLA,
                level = opts.gladiator or 15,
                quests = quests,
                gmLevel = 4,
            })
        if prog ~= nil then
            p.player:seedCharVar(progName, prog)
        end

        chat(p, '!setjob marauder')
        chat(p, '!setplayerlevel ' .. (opts.marauder or 30))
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
        return p:trigger(actorIn(p, thanalan, 'War0j1_Battle_Entry'), 'pushDefault', 'push'):expectSucceeded()
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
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

                if table.concat(text) == expected then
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

    local function winDuty(p)
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:driveSignal(winSignal)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
        p:advanceTime(7):expectSucceeded()
        p:advanceTime(3):expectSucceeded()
    end

    -- Native settlement reads the saved Prog, which a seeded variable never writes.
    local function wonDuty()
        local p = enterDuty()
        winDuty(p)
        assert(progOf(p) == 20)
        return p
    end

    local function playTurnIn(p)
        talkTo(p, thanalan, 'Curious_Gorge'):expectDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventJob')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
    end

    local function assertPaidOnce(p)
        p:assertNoQuest(questId)
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, soul) == 1, 'one Soul of the Warrior')
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1, 'one Keeper\'s Hymn')
        chat(p, '!addactions war')
        assert(hasChat(p, 'Granted 4 job actions; 1 already known.'), 'Vengeance should be learned once')
    end

    local function assertUnpaid(p)
        p:assertHasQuest(questId)
        assert(progOf(p) == 20, 'the turn-in waits at Prog 20, got ' .. tostring(progOf(p)))
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, soul) == 0)
        assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 0)
    end

    it('declares the native reward, the duty and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 2661 and reward.gil == nil and reward.keyItems == nil and reward.commands == nil)
        assert(#reward.items == 1 and reward.items[1].itemId == 3020410 and reward.items[1].quantity == 1)
        assert(quest.rewards['command:learned'].commands[1] == 27186)
        local area = quest.contentAreas.antlings
        assert(area.content == contentName and area.actor == 'War0j101' and area.contentZoneId == thanalan and
            area.maxPartySize == 4)
        assert(quest.phases[0].markers[1] == 11220001)
        assert(quest.phases[1].markers[1] == 11220002)
        assert(quest.phases[2].markers[1] == 11220003)
        local trigger = quest.phases[1].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == 'War0j1_Battle_Entry')
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(bahamut.instance.lookup[contentName] == 'Western_Thanalan/Pride_and_Duty')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('offers at Neale and accepts into Prog 0', function()
        local p = start(limsa, nil)
        talkTo(p, limsa, 'Neale'):expectDelegatedEvent('processEventStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.CURIOUS_GORGE, bahamut.questIcon.MAP)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = start(limsa, nil)
        talkTo(p, limsa, 'Neale'):expectDelegatedEvent('processEventStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    for name, levels in pairs({ ['Marauder 30'] = { marauder = 29 }, ['Gladiator 15'] = { gladiator = 14 } }) do
        it('does not offer below ' .. name, function()
            local p = start(limsa, nil, levels)
            talkTo(p, limsa, 'Neale'):expectNoDelegatedEvent('processEventStart')
            p:assertNoQuest(questId)
        end)
    end

    for _, prog in ipairs({ 0, 10, 20 }) do
        it('repeats Neale\'s reminder at Prog ' .. prog, function()
            local p = start(limsa, prog)
            talkTo(p, limsa, 'Neale'):expectDelegatedEvent('processEventStartAfter')
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == prog)
        end)
    end

    it('briefs at Curious Gorge and arms the duty entry', function()
        local p = start(thanalan, 0)
        talkTo(p, thanalan, 'Curious_Gorge'):expectDelegatedEvent('processEventCurious')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, 'War0j1_Battle_Entry')

        talkTo(p, thanalan, 'Curious_Gorge'):expectDelegatedEvent('processEventCuriousAfter')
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

    it('enters the duty with four antling workers', function()
        local p = enterDuty()
        assert(p:findDirector(directorPath) ~= 0, 'the duty director should be the content area\'s own')
        local spawned = {}
        for index = 1, #p.last.zoneInClientSends do
            local packet = p.last.zoneInClientSends[index]
            if packet.opcode == 0x00CA then
                spawned[packet.sourceId] = true
            end
        end

        -- Content member 0x40000 + the member numbers 115 to 118 of the four spawn rows.
        local base = 1073741824 + thanalan * 524288 + 0x40000
        for member = 115, 118 do
            assert(spawned[base + member], 'the zone-in must spawn member ' .. member)
        end
    end)

    it('advances to Prog 20 and returns to the open desert on the win', function()
        local p = enterDuty()
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)

        p:driveSignal(winSignal)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded()
        p:assertWaitTime(7)
        p:advanceTime(7):expectSucceeded()
        local toast, logLine
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            if packet.opcode == 0x0133 then
                toast = toast or index
            elseif messageOpcodes[packet.opcode] then
                logLine = logLine or index
            end
        end

        assert(toast and logLine and toast < logLine, 'the toast precedes its log line')
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1)
        assert(gameMessageCount(p, journalUpdatedText) == 0)
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10, 'Prog waits for the slice that does not park again')

        p:assertWaitTime(3)
        p:advanceTime(3):expectSucceeded()
        assert(gameMessageCount(p, journalUpdatedText) == 1)
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0, 'the line is sent once per win')
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
        p:assertPhase(questId, 2)
        assert(progOf(p) == 20)
        p:expectEnd()
        p:assertZone(thanalan):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'War0j1_Battle_Entry')
    end)

    it('pays each reward once and completes', function()
        local p = wonDuty()
        playTurnIn(p)
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        assertPaidOnce(p)

        talkTo(p, thanalan, 'Curious_Gorge'):expectNoDelegatedEvent('processEventClear')
    end)

    for name, learned in pairs({ ['the soul'] = false, ['the soul and the action'] = true }) do
        it('repeats harmlessly after a turn-in cut off after ' .. name, function()
            local p = wonDuty()
            chat(p, '!addkeyitem ' .. soul)
            if learned then
                chat(p, '!addactions war')
            end

            playTurnIn(p)
            p:assertNoQuest(questId)
            assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, soul) == 1)
            assert(p.player:itemCount(bahamut.inventoryLocation.NORMAL, hymn) == 1)
        end)
    end

    it('changes nothing with a full bag', function()
        local p = start(thanalan, 20)
        p:fillBag(bahamut.item.CARBONIZED_MATTER)
        talkTo(p, thanalan, 'Curious_Gorge'):expectNoDelegatedEvent('processEventClear'):expectEnd()
        assertUnpaid(p)
    end)

    it('refuses the turn-in on another class', function()
        local p = start(thanalan, 20)
        chat(p, '!setjob gladiator')
        talkTo(p, thanalan, 'Curious_Gorge'):expectDelegatedEvent('processEventChuui2')
            :expectNoDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded():expectEnd()
        assertUnpaid(p)
    end)

    it('pays nothing when the class changes during a scene', function()
        local p = start(thanalan, 20)
        talkTo(p, thanalan, 'Curious_Gorge'):expectDelegatedEvent('processEventClear')
        chat(p, '!setjob gladiator')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEventJob')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        assertUnpaid(p)
    end)

    describe('turn-in handler', function()
        -- Runs the Gorge turn-in against recorded calls.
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

            local handler = quest.sections[3][thanalan].Curious_Gorge.onTrigger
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

        it('plays the captured scenes, then grants the soul and action before settling', function()
            local ops, checked = run({})
            assert(names(ops) == 'processEventClear processEventJob sqrwa end soul learn settle', names(ops))
            assert(ops[2][2] == 2000203)
            local args = { 2661, 1, 1, 7, 9, 10 }
            for index, value in ipairs(args) do
                assert(ops[3][index + 1] == value, 'sqrwa argument ' .. index)
            end

            assert(ops[5][2] == 2000203 and ops[6][2] == 27186)
            assert(ops[7][2] == 'completion:event' and ops[7][3] == 20 and ops[7][4] == 30 and ops[7][5] == true)
            assert(checked.keyItems[1] == 2000203 and checked.items[1].itemId == 3020410)
        end)

        it('changes nothing when the reward does not fit', function()
            local ops = run({ room = bahamut.invError.FULL })
            assert(names(ops) == 'end', names(ops))
        end)

        it('stops before the action when the soul cannot be given', function()
            local ops = run({ soul = false })
            assert(names(ops) == 'processEventClear processEventJob sqrwa end soul', names(ops))
        end)
    end)

    describe('duty content script', function()
        local starterId = 0x100
        local helperId = 0x200
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001

        local function load()
            local rec = { ops = {}, spawns = {}, members = {} }
            local spawned = {}
            local area
            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local mob = { actorId = mobBase + #spawned, hp = 2973, engaged = false }
                mob.changeState = function() end
                mob.getHP = function(self) return self.hp end
                mob.getMaxHP = function() return 2973 end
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

            local starter = { actorId = starterId, dead = false, privateArea = nil, prog = 10, x = -1089.02, z = 41.01 }
            starter.isDead = function(self) return self.dead end
            starter.raise = function(self)
                rec.ops[#rec.ops + 1] = { tag = 'raise' }
                self.dead = false
            end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getCharVar = function(self) return self.prog end
            starter.getPos = function(self) return { [0] = self.x, [1] = 56.66, [2] = self.z } end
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
            assert(lines(w, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
            assert(#tagged(w, 'finished') == 1)
            assert(#tagged(w, 'eject') == (ejected and 1 or 0))
            assert(#tagged(w, 'signal') == 0, 'a failure never raises the win')
        end

        it('spawns the four antling workers and sends the entry lines', function()
            local w = load()
            local spawnIds = bahamut.battleNpcSpawn.WESTERN_THANALAN
            assert(#w.rec.spawns == 4)
            assert(w.rec.spawns[1] == spawnIds.ANTLING_WORKER_1 and w.rec.spawns[2] == spawnIds.ANTLING_WORKER_2 and
                w.rec.spawns[3] == spawnIds.ANTLING_WORKER_3 and w.rec.spawns[4] == spawnIds.ANTLING_WORKER_4)
            assert(#w.rec.members == 6 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director)
            assert(#tagged(w, 'group') == 1)

            w.tick(2)
            assert(lines(w, bahamut.gameMessage.BOUND_BY_DUTY) == 1)
            assert(lines(w, bahamut.gameMessage.TIME_REMAINING) == 1)
            local objective = tagged(w, 'msg')[2]
            assert(objective.id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                objective.param == bahamut.displayName.ANTLING_WORKER and objective.count == 4)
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

        it('wins only when all four are down', function()
            local w = load()
            w.tick()
            for index = 1, 3 do
                w.kill(index)
            end

            w.tick(20)
            assert(#tagged(w, 'signal') == 0, 'three deaths do not win')
            w.kill(4)
            w.tick(5)
            assert(#tagged(w, 'signal') == 0, 'the win waits for the settle delay')
            w.tick()
            local signals = tagged(w, 'signal')
            assert(#signals == 1 and signals[1].name == winSignal)

            w.starter.dead = true
            w.tick(3)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0, 'a won fight does not fail')
        end)

        it('keeps a win landed just before the time limit', function()
            local w = load()
            w.tick(30 * 60 - 5)
            for index = 1, 4 do
                w.kill(index)
            end

            w.tick(20)
            assert(#tagged(w, 'signal') >= 1, 'the win is raised past the limit')
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0 and #tagged(w, 'eject') == 0)
        end)

        it('counts a last kill over a knockout and the limit in the same tick', function()
            local w = load()
            w.tick(30 * 60 - 1)
            for index = 1, 4 do
                w.kill(index)
            end

            w.starter.dead = true
            w.tick(10)
            assert(#tagged(w, 'signal') >= 1)
            assert(#tagged(w, 'finished') == 0 and #tagged(w, 'phase') == 0)
        end)

        it('fails a win that the quest never closes', function()
            local w = load()
            w.tick()
            for index = 1, 4 do
                w.kill(index)
            end

            w.tick(6)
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

        it('raises a starter down when a helper lands the last kill', function()
            local w = load()
            w.addHelper()
            w.tick()
            w.starter.dead = true
            for index = 1, 4 do
                w.kill(index)
            end

            w.tick(10)
            assert(#tagged(w, 'raise') == 1 and not w.starter.dead)
            assert(#tagged(w, 'signal') >= 1 and #tagged(w, 'finished') == 0)
        end)

        it('ejects outside the entry circle when the clock runs out', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#tagged(w, 'phase') == 0)
            w.tick(2)
            assertFailed(w, true)
            local eject = tagged(w, 'eject')[1]
            assert((eject.x - -1090.640) ^ 2 + (eject.z - 43.220) ^ 2 > 36, 'the failure spot must not re-arm the entry')
        end)

        it('warns and then fails an owner who leaves the fight', function()
            local w = load()
            w.tick()
            w.starter.z = 200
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

bahamut.test.jobHunt.describe(
    {
        title = 'Embracing the Beast',
        path = 'scripts/quests/job/war/02_Embracing_the_Beast.lua',
        questId = bahamut.quest.job.warrior.EMBRACING_THE_BEAST,
        unlockId = bahamut.quest.job.warrior.PRIDE_AND_DUTY_WILL_TAKE_YOU_FROM_THE_MOUNTAIN,
        classId = bahamut.classId.MRD,
        className = 'marauder',
        secondaryId = bahamut.classId.GLA,
        jobId = bahamut.jobId.WAR,
        jobName = 'warrior',
        jobKey = 'war',
        commandId = 27187,
        targetId = 2100309,
        otherId = 2105513,
        pearlRow = 28,
        zoneId = bahamut.zone.WESTERN_THANALAN,
        giver = 'Curious_Gorge',
        offerEvent = 'processEventCURIOUS_GORGEStart',
        reminderEvent = 'processEvent000',
    })
