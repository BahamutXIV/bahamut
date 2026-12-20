-----------------------------------
-- Spec: Fisher class quests
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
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
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/action.lua')
dofile('scripts/utils/utils.lua')
dofile('scripts/globals/interaction/quest_items.lua')

local FISHER = 41

local function newWalk(zoneId, level, completed, quests)
    local p = bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = FISHER,
            level = level,
            completed = completed or {},
            quests = quests or {},
            gmLevel = 3,
        })
    return p
end

-- Holds the quest at a phase, with each named flag set.
local function startAt(zoneId, level, questId, prog, flags)
    local p = newWalk(zoneId, level, {}, { { id = questId, phase = prog } })
    p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
    for _, flag in ipairs(flags or {}) do
        p.player:seedCharVar('Quest[' .. questId .. ']' .. flag, 1)
    end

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

local function chat(p, text)
    p.last = p.player:sendChat(text)
    p:expectSucceeded()
end

-- Abandons and re-adds the quest while a scene is parked, then lets the scene resume.
local function replaceDuringScene(p, questId)
    chat(p, '!quest remove ' .. questId)
    chat(p, '!quest add ' .. questId)
    p:advanceEvent():expectSucceeded()
end

local function progOf(p, questId)
    return p.player:getCharVar('Quest[' .. questId .. ']Prog')
end

local function addItems(p, itemId, count)
    for _ = 1, count do
        chat(p, '!additem ' .. itemId .. ' 1 1')
    end
end

-- The walk has no inventory read, so possession is probed through the GM
-- command, which removes one copy and says so.
local function takesOne(p, itemId)
    p.last = p.player:sendChat('!delitem ' .. itemId)
    p:expectSucceeded()
    local text = {}
    for index = 1, #p.last.clientSends do
        local payload = p.last.clientSends[index].payload
        for byte = 1, #payload do
            local value = payload[byte]
            text[#text + 1] = (value >= 32 and value < 127) and string.char(value) or ' '
        end
    end

    return string.find(table.concat(text), 'Requested removal of 1 x', 1, true) ~= nil
end

local function stepTalk(p, zoneId, uniqueId, questId, eventName, toPhase)
    talkTo(p, zoneId, uniqueId):expectDelegatedEvent(eventName)
    p:advanceEvent():expectSucceeded():expectEnd()
    p:assertPhase(questId, toPhase)
    assert(progOf(p, questId) == toPhase, 'the step holds Prog ' .. toPhase .. ', got ' .. tostring(progOf(p, questId)))
end

local LIMSA = bahamut.zone.LIMSA_LOMINSA_230

-- An off-class talk gets the actor's normal reply. A greeting is answered and
-- closed so it cannot park ahead of the next talk; a nil greeting names an actor
-- whose own script closes the talk with no scene.
local function talkOffClass(p, uniqueId, heldEvent, greeting)
    local talk = talkTo(p, LIMSA, uniqueId):expectNoDelegatedEvent(heldEvent)
    if greeting == nil then
        talk:expectEnd()
        return
    end

    talk:expectDelegatedEvent(greeting)
    p:advanceEvent():expectSucceeded():expectEnd()
end

describe('To Fight a Fishback walkthrough', function()
    local questId = bahamut.quest.class.fisher.TO_FIGHT_A_FISHBACK
    local questPath = 'scripts/quests/class/fsh/01_To_Fight_a_Fishback.lua'
    local prerequisite = bahamut.quest.mainScenario.FADE_TO_WHITE
    local remora = bahamut.item.PIXIE_REMORA

    local function accept(p)
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEventNnmulikaStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
    end

    local function reachFishing(p)
        accept(p)
        stepTalk(p, LIMSA, 'Maisie', questId, 'processEvent010', 1)
    end

    it('declares the rewards, phases, and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 1760 and reward.gil == 20000)
        assert(reward.items[1].itemId == bahamut.item.YEW_FISHING_ROD)
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.MAISIE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.toFightAFishback.MAISIE)
        assert(quest.phases[1].markers[1].marker == bahamut.journalMarker.toFightAFishback.OBJECTIVE)
        assert(quest.phases[1].markers[6].marker == bahamut.journalMarker.toFightAFishback.MAISIE2)
        assert(quest.offers[1][LIMSA].Nnmulika.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
    end)

    it('does not offer without Fade to White', function()
        local p = newWalk(LIMSA, 20)
        talkTo(p, LIMSA, 'Nnmulika'):expectNoDelegatedEvent('processEventNnmulikaStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 20', function()
        local p = newWalk(LIMSA, 19, { prerequisite })
        talkTo(p, LIMSA, 'Nnmulika'):expectNoDelegatedEvent('processEventNnmulikaStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(LIMSA, 20, { prerequisite })
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEventNnmulikaStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('walks the route from the offer to completion', function()
        local p = newWalk(LIMSA, 20, { prerequisite })
        reachFishing(p)
        p:assertQuestEnpc(questId, bahamut.enpcClass.MAISIE, bahamut.questIcon.MAP)
        p:assertCounter(questId, 0, 5)

        -- A short catch replays the scene as a reminder and keeps the phase.
        addItems(p, remora, 4)
        talkTo(p, LIMSA, 'Maisie'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 1)
        p:assertCounter(questId, 0, 1)

        addItems(p, remora, 1)
        talkTo(p, LIMSA, 'Maisie'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
        assert(not takesOne(p, remora), 'the delivery takes all five fish')
        assert(takesOne(p, bahamut.item.YEW_FISHING_ROD), 'Maisie hands over the Yew Fishing Rod')
    end)

    it('completes nothing when a fish leaves the bag during the reward scene', function()
        local p = newWalk(LIMSA, 20, { prerequisite })
        reachFishing(p)
        addItems(p, remora, 5)
        talkTo(p, LIMSA, 'Maisie'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        assert(takesOne(p, remora), 'the bag should hold the fish')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertHasQuest(questId):assertPhase(questId, 1)
    end)

    it('counts only the fish netted after the briefing', function()
        local p = newWalk(LIMSA, 20, { prerequisite })
        addItems(p, remora, 1)
        reachFishing(p)
        addItems(p, remora, 2)
        talkTo(p, LIMSA, 'Maisie'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 1)
        p:assertCounter(questId, 0, 3)
        p:assertCounter(questId, 1, 1)

        addItems(p, remora, 3)
        talkTo(p, LIMSA, 'Maisie'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
        assert(takesOne(p, remora), 'the stock held before the briefing stays')
        assert(not takesOne(p, remora), 'only the stock held before the briefing stays')
    end)

    it('holds the delivery while another class is active and pays once as a Fisher again', function()
        local p = newWalk(LIMSA, 20, { prerequisite })
        reachFishing(p)
        addItems(p, remora, 5)

        chat(p, '!setjob gladiator')
        talkOffClass(p, 'Maisie', 'processEvent020', 'defaultTalkWithMaisie_001')
        p:assertHasQuest(questId):assertPhase(questId, 1)
        assert(progOf(p, questId) == 1, 'an off-class talk keeps Prog 1, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob fisher')
        talkTo(p, LIMSA, 'Maisie'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
        assert(not takesOne(p, remora), 'the held delivery keeps all five fish until the Fisher turn-in')
        assert(takesOne(p, bahamut.item.YEW_FISHING_ROD), 'Maisie hands over the Yew Fishing Rod once')
        assert(not takesOne(p, bahamut.item.YEW_FISHING_ROD), 'the rod is paid only once')
    end)

    -- The count recheck after the reward scene must not read a replaced run's stale handle.
    it('does not recheck or complete a run replaced during the reward scene', function()
        local p = newWalk(LIMSA, 20, { prerequisite })
        reachFishing(p)
        addItems(p, remora, 5)
        talkTo(p, LIMSA, 'Maisie'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        replaceDuringScene(p, questId)
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
        assert(takesOne(p, remora), 'a replaced run takes no fish')
    end)
end)

describe('The Beast of the Barrel walkthrough', function()
    local questId = bahamut.quest.class.fisher.THE_BEAST_OF_THE_BARREL
    local questPath = 'scripts/quests/class/fsh/02_The_Beast_of_the_Barrel.lua'
    local prerequisite = bahamut.quest.class.fisher.TO_FIGHT_A_FISHBACK

    it('declares the rewards, phases, and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 3420 and reward.gil == 30000)
        assert(quest.rewards['subligar:traded'].items[1].itemId == bahamut.item.STAR_SPANGLED_SUBLIGAR)
        assert(quest.rewards['feed:received'].keyItems[1] == bahamut.item.BARREL_FEED)
        assert(quest.rewards['barrel:fed'].keyItems[1] == bahamut.item.WAWALAGO_MESSAGE)
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.SISIPU_EMOTE)
        assert(quest.phases[10].enpcs[1].enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER)
        assert(quest.phases[10].enpcs[1].push == true and quest.phases[10].enpcs[1].icon == bahamut.questIcon.HIDE)
        assert(quest.phases[22].enpcs[1].emote == true)
        assert(quest.phases[22].markers[4].marker == bahamut.journalMarker.theBeastOfTheBarrel.OBJECTIVE4)
        assert(quest.phases[40].markers[1] == bahamut.journalMarker.theBeastOfTheBarrel.WAWALAGO)
        assert(quest.phases[45].markers[1] == bahamut.journalMarker.theBeastOfTheBarrel.NNMULIKA)
        assert(quest.offers[1][LIMSA].Nnmulika.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
    end)

    it('keeps the feed for a later talk while the key item package is full', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local completion
        for _, section in ipairs(quest.sections) do
            local zoneTable = section[LIMSA]
            if zoneTable and zoneTable.Sisipu and zoneTable.onFinish and zoneTable.onFinish['processEvent010'] then
                completion = zoneTable.onFinish['processEvent010']
                break
            end
        end

        assert(completion, 'the feed scene must own a completion')
        local transitions = {}
        local owned =
        {
            questId = questId,
            getPhase = function() return 0 end,
            transition = function(_self, spec)
                transitions[#transitions + 1] = spec
                return 'applied'
            end,
            updateENpcs = function() end,
        }
        local package =
        {
            capacity = 1,
            stacks = { { itemId = bahamut.item.IMPERIAL_LETTER, quantity = 1, quality = 1 } },
            added = {},
            getItemAtSlot = function(self, slot) return self.stacks[slot + 1] end,
            hasItem = function(self, itemId)
                for _, stack in ipairs(self.stacks) do
                    if stack.itemId == itemId then
                        return true
                    end
                end

                return false
            end,
            addItem = function(self, itemId, quantity, quality)
                self.added[#self.added + 1] = itemId
                self.stacks[#self.stacks + 1] = { itemId = itemId, quantity = quantity, quality = quality }
                return bahamut.invError.SUCCESS
            end,
        }
        local messages = {}
        local player =
        {
            getID = function() return 0x5c4 end,
            getQuest = function() return owned end,
            getCharVar = function() return 0 end,
            getItemPackage = function() return package end,
            sendGameMessage = function(_self, _master, messageId)
                messages[#messages + 1] = messageId
            end,
        }
        local savedWorldMaster = _G.getWorldMaster
        _G.getWorldMaster = function() return {} end
        local ok, err = pcall(function()
            bahamut.quest.clearCompletions(player:getID())
            bahamut.quest.armCompletion(player, owned, 'eventFinish')
            completion(player, {}, owned, 'processEvent010', 'eventFinish', nil)
            assert(#transitions == 0 and #package.added == 0,
                'a full package must keep the phase and the feed')

            package.stacks = {}
            bahamut.quest.armCompletion(player, owned, 'eventFinish')
            completion(player, {}, owned, 'processEvent010', 'eventFinish', nil)
            assert(#transitions == 1 and transitions[1].milestone == 'feed:received' and
                #package.added == 1 and package.added[1] == bahamut.item.BARREL_FEED and
                #messages == 1 and messages[1] == bahamut.gameMessage.OBTAIN_KEY_ITEM,
                'a later talk with room must advance and hand over the feed with its key item line')
        end)
        _G.getWorldMaster = savedWorldMaster
        bahamut.quest.clearCompletions(player:getID())
        assert(ok, err)
    end)

    it('does not offer without To Fight a Fishback', function()
        local p = newWalk(LIMSA, 30)
        talkTo(p, LIMSA, 'Nnmulika'):expectNoDelegatedEvent('processEventNnmulikaStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 30', function()
        local p = newWalk(LIMSA, 29, { prerequisite })
        talkTo(p, LIMSA, 'Nnmulika'):expectNoDelegatedEvent('processEventNnmulikaStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(LIMSA, 30, { prerequisite })
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEventNnmulikaStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('does not complete a run replaced during the reward scene', function()
        local p = startAt(LIMSA, 30, questId, 45)
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEvent075')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        replaceDuringScene(p, questId)
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
    end)

    it('holds the reward while another class is active and pays once as a Fisher again', function()
        local p = startAt(LIMSA, 30, questId, 45)

        chat(p, '!setjob gladiator')
        talkOffClass(p, 'Nnmulika', 'processEvent075')
        p:assertHasQuest(questId):assertPhase(questId, 45)
        assert(progOf(p, questId) == 45, 'an off-class talk keeps Prog 45, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob fisher')
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEvent075')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)
end)

describe('Polishing the Mast walkthrough', function()
    local questId = bahamut.quest.class.fisher.POLISHING_THE_MAST
    local questPath = 'scripts/quests/class/fsh/03_Polishing_the_Mast.lua'
    local prerequisite = bahamut.quest.class.fisher.THE_BEAST_OF_THE_BARREL

    -- The integer operands that follow the delegated method name on its event packet.
    local function eventOperands(p, name)
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            if packet.opcode == 0x0130 then
                local payload = packet.payload
                for start = 1, #payload - #name - 1 do
                    local matched = payload[start] == 0x02 and payload[start + #name + 1] == 0
                    for offset = 1, #name do
                        matched = matched and payload[start + offset] == string.byte(name, offset)
                    end

                    if matched then
                        local operands = {}
                        local cursor = start + #name + 2
                        while payload[cursor] == 0x00 do
                            operands[#operands + 1] = payload[cursor + 1] * 0x1000000 + payload[cursor + 2] * 0x10000
                                + payload[cursor + 3] * 0x100 + payload[cursor + 4]
                            cursor = cursor + 5
                        end

                        return operands
                    end
                end
            end
        end

        error('no delegated event ' .. name, 2)
    end

    it('names the rolled fish and the bells left in the sale lines', function()
        local p = startAt(LIMSA, 36, questId, 5)
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEvent015')
        local operands = eventOperands(p, 'processEvent015')
        local slot = operands[1]
        assert(#operands == 1 and slot >= 1 and slot <= 5, 'the briefing names one fish slot')
        p:assertCounter(questId, 0, slot)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertCounter(questId, 0, slot)

        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEvent015_3')
        operands = eventOperands(p, 'processEvent015_3')
        assert(#operands == 2 and operands[1] == slot and operands[2] == 3,
            'the reminder names the same fish with all three bells left')
        p:advanceEvent():expectSucceeded():expectEnd()

        -- A part-spent bell counts as a whole one.
        local deadline = 'Quest[' .. questId .. ']SaleDeadline'
        p.player:seedCharVar(deadline, p.player:getCharVar(deadline) - 300)
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEvent015_3')
        assert(eventOperands(p, 'processEvent015_3')[2] == 2, '225 seconds is a part of a second bell')
        p:advanceEvent():expectSucceeded():expectEnd()
    end)

    it('declares the rewards, phases, and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        assert(quest.rewards['completion:event'].exp == 4720 and quest.rewards['completion:event'].gil == 36000)
        assert(quest.rewards['fish:sold'].gil == 1000)
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER)
        assert(quest.phases[0].enpcs[1].push == true and quest.phases[0].enpcs[1].icon == bahamut.questIcon.HIDE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.polishingTheMast.OBJECTIVE)
        assert(quest.phases[5].markers[1] == bahamut.journalMarker.polishingTheMast.NNMULIKA)
        assert(quest.phases[25].markers[3].marker == bahamut.journalMarker.polishingTheMast.MAISIE)
        assert(quest.phases[28].markers[1] == bahamut.journalMarker.polishingTheMast.NNMULIKA2)
        assert(quest.offers[1][LIMSA].Nnmulika.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
    end)

    it('does not offer without The Beast of the Barrel', function()
        local p = newWalk(LIMSA, 36)
        talkTo(p, LIMSA, 'Nnmulika'):expectNoDelegatedEvent('processEventNnmulikaStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 36', function()
        local p = newWalk(LIMSA, 35, { prerequisite })
        talkTo(p, LIMSA, 'Nnmulika'):expectNoDelegatedEvent('processEventNnmulikaStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(LIMSA, 36, { prerequisite })
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEventNnmulikaStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('does not complete a run replaced during the reward scene', function()
        local p = startAt(LIMSA, 36, questId, 28)
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEvent070')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        replaceDuringScene(p, questId)
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
    end)

    it('holds the report while another class is active and pays once as a Fisher again', function()
        local p = startAt(LIMSA, 36, questId, 28)

        chat(p, '!setjob gladiator')
        talkOffClass(p, 'Nnmulika', 'processEvent070')
        p:assertHasQuest(questId):assertPhase(questId, 28)
        assert(progOf(p, questId) == 28, 'an off-class talk keeps Prog 28, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob fisher')
        talkTo(p, LIMSA, 'Nnmulika'):expectDelegatedEvent('processEvent070')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)
end)
