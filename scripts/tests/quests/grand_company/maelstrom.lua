-----------------------------------
-- Spec: Maelstrom
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/grand_company.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/initial_town.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/data/officer_clearing.lua')
dofile('scripts/globals/interaction/quest_items.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/data/company_field_posts.lua')

describe('Testing the Waters walkthrough', function()
    local questId = bahamut.quest.grandCompany.maelstrom.TESTING_THE_WATERS
    local prerequisite = bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY
    local milestone = 'Quest[' .. questId .. ']Milestone:completion:event'

    local function start(level, completed)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MAELSTROM_COMMAND,
                mainSkill = 3,
                level = level,
                completed = completed,
                gmLevel = 3,
            })
        p.guincum = p.app:scriptActorId(bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum')
        assert(p.guincum ~= 0, 'the production Guincum spawn must exist')
        return p
    end

    local sealItem = 1000201
    local unranked = 'Company 0; ranks: Maelstrom 0, Adder 0, Flames 0.'
    local recruit = 'Company 0; ranks: Maelstrom 127, Adder 0, Flames 0.'

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- The !setgc echo (SendMessage, opcode 0x0003) reports the company and all three ranks.
    local function standing(p)
        chat(p, '!setgc')
        for index = 1, #p.last.clientSends do
            local send = p.last.clientSends[index]
            if send.opcode == 0x0003 then
                local out = {}
                for i = 0x24 + 1, #send.payload do
                    if send.payload[i] == 0 then
                        break
                    end

                    out[#out + 1] = string.char(send.payload[i])
                end

                return table.concat(out)
            end
        end

        error('the !setgc echo was not sent')
    end

    local function talk(p)
        return p:trigger(p.guincum, 'talkDefault', 'talk'):expectSucceeded()
    end

    it('declares the phase zero reward flag and Guincum journal marker', function()
        local quest = bahamut.test.msq.loadFixtureScript(
            'scripts/quests/grand_company/maelstrom/02_Testing_the_Waters.lua')
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM)
        assert(quest.phases[0].enpcs[1].icon == bahamut.questIcon.PLATE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.testingTheWaters.GUINCUM)
        assert(bahamut.journalMarker.testingTheWaters.GUINCUM == 11150003)
        assert(quest.offers[1][bahamut.zone.MAELSTROM_COMMAND].Storm_Guincum.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        assert(quest.rewards['completion:event'].exp == 1100)
        assert(quest.rewards['completion:event'].seal_company == 1)
        assert(quest.rewards['completion:event'].seal_amount == 250)
    end)

    it('does not induct when the journal refuses the quest', function()
        local quest = bahamut.test.msq.loadFixtureScript(
            'scripts/quests/grand_company/maelstrom/02_Testing_the_Waters.lua')
        local inducted = false
        local player =
        {
            addQuest = function() return false end,
            inductGrandCompanyRecruit = function() inducted = true end,
        }
        local offer = quest.offers[1][bahamut.zone.MAELSTROM_COMMAND].Storm_Guincum.onTrigger
        setfenv(offer, setmetatable({ getStaticActor = function(name) return name end }, { __index = getfenv(offer) }))
        local actions = offer(player, {}).actions

        actions[#actions].actionFunc(player, {})
        assert(not inducted, 'a full journal must not induct the recruit')
    end)

    -- Guincum offers The Price of Integrity first, under the same Start name.
    it('does not offer without The Price of Integrity', function()
        local p = start(22, {})
        talk(p):expectDelegatedEvent('processEventGUINCUMStart')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('processEventGUINCUMEnd')
        p:assertHasQuest(prerequisite):assertNoQuest(questId)
    end)

    it('does not offer below level 22', function()
        local p = start(21, { prerequisite })
        talk(p):expectNoDelegatedEvent('processEventGUINCUMStart')
            :expectEventFn('eventTalkExclusive')
        p:assertNoQuest(questId)
    end)

    it('inducts the recruit and completes in one talk', function()
        local p = start(22, { prerequisite })
        assert(standing(p) == unranked)
        talk(p):expectDelegatedEvent('processEventGUINCUMStart'):assertNoQuest(questId)
        -- The quest completes only after End resumes.
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEventGUINCUMEnd')
            :assertHasQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(standing(p) == recruit, 'acceptance must leave a recruit, not an enlisted member')
        -- Completion clears the quest's CharVars; native coverage checks the recorded milestone and rewards.
        assert(p.player:getCharVar(milestone) == 0)
        talk(p):expectNoDelegatedEvent('processEventGUINCUMStart'):expectEventFn('eventTalkExclusive')
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('leaves no quest when Start answers ' .. answer, function()
            local p = start(22, { prerequisite })
            talk(p):expectDelegatedEvent('processEventGUINCUMStart')
            p:advanceEvent(answer):expectSucceeded():expectEnd()
                :expectNoDelegatedEvent('processEventGUINCUMEnd'):assertNoQuest(questId)
            assert(p.player:getCharVar(milestone) == 0)
        end)
    end

    it('retains a refused reward and retries without a second Start', function()
        local p = start(22, { prerequisite })
        chat(p, '!addcurrency ' .. sealItem .. ' 9800')
        talk(p):expectDelegatedEvent('processEventGUINCUMStart')
        p:advanceEvent(1):expectSucceeded():expectEnd()
            :expectNoDelegatedEvent('processEventGUINCUMEnd')
            :assertHasQuest(questId):assertPhase(questId, 0)
            :assertQuestEnpc(questId, bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, bahamut.questIcon.PLATE)
            :expectQuestGraphic(p.guincum, bahamut.questGraphic.COMPLETE)
        assert(p.player:getCharVar(milestone) == 0, 'refusal must not mark the reward as paid')
        assert(standing(p) == recruit, 'a refused reward must not undo induction')
        talk(p):expectEnd():expectNoDelegatedEvent('processEventGUINCUMStart')
            :expectNoDelegatedEvent('processEventGUINCUMEnd'):assertHasQuest(questId)
        chat(p, '!delcurrency ' .. sealItem .. ' 300')
        talk(p):expectNoDelegatedEvent('processEventGUINCUMStart')
            :expectDelegatedEvent('processEventGUINCUMEnd'):assertHasQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        talk(p):expectNoDelegatedEvent('processEventGUINCUMStart')
            :expectNoDelegatedEvent('processEventGUINCUMEnd'):expectEventFn('eventTalkExclusive')
    end)

    it('keeps the officer menu when no quest owns the talk', function()
        local p = start(22, { prerequisite, questId })
        talk(p):expectEventFn('eventTalkExclusive')
            :expectNoDelegatedEvent('processEventGUINCUMStart')
        p:advanceEvent():expectSucceeded():expectEventFn('eventTalkStepBreak')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
    end)
end)

describe('Seals for the Whorl walkthrough', function()
    local questId = bahamut.quest.grandCompany.maelstrom.SEALS_FOR_THE_WHORL
    local prerequisite = bahamut.quest.grandCompany.maelstrom.TESTING_THE_WATERS
    local milestone = 'Quest[' .. questId .. ']Milestone:completion:event'
    local startEvent = 'processEventFHILAHCTStart'

    local function start(level, completed)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MAELSTROM_COMMAND,
                mainSkill = 3,
                level = level,
                completed = completed,
                gmLevel = 3,
            })
        p.gnat = p.app:scriptActorId(bahamut.zone.MAELSTROM_COMMAND, 'Storm_Grizzlygnat')
        assert(p.gnat ~= 0, 'the production Grizzly Gnat spawn must exist')
        return p
    end

    local unranked = 'Company 0; ranks: Maelstrom 0, Adder 0, Flames 0.'

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- The !setgc echo (SendMessage, opcode 0x0003) reports the company and all three ranks.
    local function standing(p)
        chat(p, '!setgc')
        for index = 1, #p.last.clientSends do
            local send = p.last.clientSends[index]
            if send.opcode == 0x0003 then
                local out = {}
                for i = 0x24 + 1, #send.payload do
                    if send.payload[i] == 0 then
                        break
                    end

                    out[#out + 1] = string.char(send.payload[i])
                end

                return table.concat(out)
            end
        end

        error('the !setgc echo was not sent')
    end

    local function talk(p)
        return p:trigger(p.gnat, 'talkDefault', 'talk'):expectSucceeded()
    end

    -- World master lines ride 0x0166 to 0x0168 with the text id at payload 0x04, and
    -- addExp rides 0x0139 with its text id at 0x2E (Gladiator row 33935).
    local MESSAGE_OPCODES = { [0x0166] = true, [0x0167] = true, [0x0168] = true }
    local OBTAIN_ITEM = 25246
    local QUEST_COMPLETE = 25086
    local EXP_EARNED = 33935

    local function sendCount(p, opcode, offset, textId)
        local count = 0
        for index = 1, #p.last.clientSends do
            local send = p.last.clientSends[index]
            if (send.opcode == opcode or opcode == nil and MESSAGE_OPCODES[send.opcode]) and
                send.payload[offset + 1] + send.payload[offset + 2] * 0x100 == textId then
                count = count + 1
            end
        end

        return count
    end

    -- The native settlement pays the EXP and the completion in one reply. The quest has no seal or item reward.
    local function assertPaidOnce(p)
        assert(sendCount(p, 0x0139, 0x2E, EXP_EARNED) == 1, 'the EXP grant must send one earned line')
        assert(sendCount(p, nil, 0x04, QUEST_COMPLETE) == 1, 'completion must send one complete line')
        assert(sendCount(p, nil, 0x04, OBTAIN_ITEM) == 0, 'the quest must not grant an item or seals')
    end

    it('declares a seal-less EXP reward and the Grizzly Gnat offer', function()
        local quest = bahamut.test.msq.loadFixtureScript(
            'scripts/quests/grand_company/maelstrom/03_Seals_for_the_Whorl.lua')
        assert(quest.settlement == 'native')
        assert(quest.rewards['completion:event'].exp == 1100)
        assert(quest.rewards['completion:event'].seal_company == nil)
        assert(quest.rewards['completion:event'].seal_amount == nil)
        assert(quest.rewards['completion:event'].items == nil)
        assert(quest.phases == nil, 'the quest declares no journal marker or ENpc overlay')
        assert(quest.offers[1][bahamut.zone.MAELSTROM_COMMAND].Storm_Grizzlygnat.onSpawnGraphic ==
            bahamut.questGraphic.AVAILABLE)
    end)

    -- Each case starts its own walkthrough player in its own test.
    for _, case in ipairs(
        {
            { name = 'without Testing the Waters', level = 22, completed = {} },
            { name = 'below level 22',             level = 21, completed = { prerequisite } },
        }) do
        it('does not offer ' .. case.name, function()
            local p = start(case.level, case.completed)
            talk(p):expectNoDelegatedEvent(startEvent)
            p:assertNoQuest(questId)
        end)
    end

    it('does not offer the quest to a member of another company', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 2 11')
        talk(p):expectNoDelegatedEvent(startEvent)
        p:assertNoQuest(questId)
    end)

    it('completes and pays once in one talk without inducting a recruit', function()
        local p = start(22, { prerequisite })
        assert(standing(p) == unranked)
        talk(p):expectDelegatedEvent(startEvent):assertNoQuest(questId)
        -- The quest settles when Start resumes, with no closing event.
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
        assert(standing(p) == unranked, 'acceptance must not induct a recruit')
        assert(p.player:getCharVar(milestone) == 0)
        talk(p):expectNoDelegatedEvent(startEvent)
        p:assertNoQuest(questId)
    end)

    it('offers the quest to a Maelstrom member ahead of the shop', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 1 11')
        talk(p):expectDelegatedEvent(startEvent):expectNoEventFn('eventTalkPreJoin')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('leaves no quest when Start answers ' .. answer, function()
            local p = start(22, { prerequisite })
            talk(p):expectDelegatedEvent(startEvent)
            p:advanceEvent(answer):expectSucceeded():expectEnd():assertNoQuest(questId)
            assert(sendCount(p, 0x0139, 0x2E, EXP_EARNED) == 0, 'a declined offer must not pay')
            assert(p.player:getCharVar(milestone) == 0)
            talk(p):expectDelegatedEvent(startEvent)
        end)
    end

    -- A quest left active at Prog 0 is the state a failed settlement leaves behind.
    it('offers an accepted but unsettled quest again and pays once', function()
        local p = start(22, { prerequisite })
        chat(p, '!quest add ' .. questId)
        p:assertHasQuest(questId)
        talk(p):expectDelegatedEvent(startEvent):assertHasQuest(questId)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
        talk(p):expectNoDelegatedEvent(startEvent)
    end)

    it('keeps an unsettled quest when the retry is declined', function()
        local p = start(22, { prerequisite })
        chat(p, '!quest add ' .. questId)
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(0):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(sendCount(p, 0x0139, 0x2E, EXP_EARNED) == 0, 'a declined retry must not pay')
        talk(p):expectDelegatedEvent(startEvent)
    end)

    it('accepts afresh and pays once when the quest is abandoned while Start is open', function()
        local p = start(22, { prerequisite })
        chat(p, '!quest add ' .. questId)
        talk(p):expectDelegatedEvent(startEvent)
        chat(p, '!quest remove ' .. questId)
        p:assertNoQuest(questId)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
    end)

    it('keeps the company shop menu for a member when no quest owns the talk', function()
        -- Testing the Waters is not complete, so the quest is not offered.
        local p = start(22, {})
        chat(p, '!setgc 1 11')
        talk(p):expectEventFn('eventTalkPreJoin'):expectNoDelegatedEvent(startEvent)
        p:advanceEvent():expectSucceeded():expectEventFn('eventTalkMainMenu')
        p:advanceEvent(-1):expectSucceeded():expectEventFn('eventTalkStepBreak')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('keeps the company shop refusal for a non-member when no quest owns the talk', function()
        local p = start(22, {})
        talk(p):expectEventFn('eventTalkStepCantUse'):expectNoDelegatedEvent(startEvent)
        p:advanceEvent():expectSucceeded():expectEventFn('eventTalkStepBreak')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('shows the offer icon on a streamed Grizzly Gnat and clears it once the quest settles', function()
        local p = start(22, { prerequisite })
        p.player:seedStreamedActor(p.gnat)
        -- Settlement queues a spawn-hook refresh, which this send list carries.
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        p:expectQuestGraphic(p.gnat, bahamut.questGraphic.NONE)
    end)

    it('returns a Maelstrom member to the shop after the quest completes', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 1 11')
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        talk(p):expectEventFn('eventTalkPreJoin'):expectNoDelegatedEvent(startEvent)
    end)
end)

describe('The Price of Integrity walkthrough', function()
    local questId = bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY
    local testingQuestId = bahamut.quest.grandCompany.maelstrom.TESTING_THE_WATERS
    local questPath = 'scripts/quests/grand_company/maelstrom/01_The_Price_of_Integrity.lua'
    local contentPath = 'scripts/instances/quests/Eastern_La_Noscea/The_Price_of_Integrity.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0l101'
    local contentName = 'SimpleContentCom0l101'
    local contentAreaType = 1
    local winSignal = 'com0l1FamiliarDefeated'
    local journalByProg = { [0] = 0, [10] = 1, [20] = 2, [30] = 3 }
    -- World master lines ride 0x0166 to 0x0168 with the text id at payload offset 0x04.
    local messageOpcodes = { [0x0166] = true, [0x0167] = true, [0x0168] = true }

    local function start(zoneId, prog, level)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = zoneId,
                mainSkill = 3,
                level = level or 22,
                quests = prog ~= nil and { { id = questId, phase = journalByProg[prog] } } or {},
                gmLevel = 3,
            })
        if prog ~= nil then
            p.player:seedCharVar('Quest[' .. questId .. ']Prog', prog)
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

    local function pushOn(p, zoneId, uniqueId)
        return p:trigger(actorIn(p, zoneId, uniqueId), 'pushDefault', 'push'):expectSucceeded()
    end

    local function progOf(p)
        return p.player:getCharVar('Quest[' .. questId .. ']Prog')
    end

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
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

    local function gameMessageIndex(p, textId)
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            if messageOpcodes[packet.opcode] and packet.payload[5] + packet.payload[6] * 0x100 == textId then
                return index
            end
        end

        return nil
    end

    -- The numeric arguments a 0x0130 delegate carries after the event name.
    local function delegatedNumbers(p, name)
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local payload = sends[index].payload
            if sends[index].opcode == 0x0130 then
                for at = 1, #payload - #name - 1 do
                    local matched = payload[at] == 0x02 and payload[at + #name + 1] == 0
                    for offset = 1, #name do
                        matched = matched and payload[at + offset] == string.byte(name, offset)
                    end

                    if matched then
                        local values = {}
                        local cursor = at + #name + 2
                        while payload[cursor] ~= nil and payload[cursor] ~= 0x0F do
                            local tag = payload[cursor]
                            if tag == 0x00 or tag == 0x01 then
                                values[#values + 1] = ((payload[cursor + 1] * 0x100 + payload[cursor + 2]) * 0x100 +
                                    payload[cursor + 3]) * 0x100 + payload[cursor + 4]
                                cursor = cursor + 5
                            elseif tag == 0x0C then
                                values[#values + 1] = payload[cursor + 1]
                                cursor = cursor + 2
                            elseif tag == 0x1B then
                                values[#values + 1] = payload[cursor + 1] * 0x100 + payload[cursor + 2]
                                cursor = cursor + 3
                            else
                                error(name .. ' must carry only numeric arguments, got tag ' .. tostring(tag))
                            end
                        end

                        return values
                    end
                end
            end
        end

        error(name .. ' was not delegated')
    end

    -- The engine projects every journal write as this line.
    local JOURNAL_UPDATED = 25116

    -- Gladiator EXP rides 0x0139 with its text id at payload 0x2E (row 33935).
    local questCompleteText = 25086
    local expEarnedText = 33935

    local function expEarnedCount(p)
        local count = 0
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            if packet.opcode == 0x0139 and packet.payload[0x2F] + packet.payload[0x30] * 0x100 == expEarnedText then
                count = count + 1
            end
        end

        return count
    end

    local function enterTrial()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 10)
        pushOn(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Com0l1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent_020')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPrivateArea(contentName, contentAreaType)
        return p
    end

    it('declares the native reward, the agreement handoff, the trial and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1760 and reward.gil == nil and reward.seal_amount == nil)
        assert(#reward.consume == 1 and reward.consume[1].itemId == bahamut.item.SIGNED_AGREEMENT and
            reward.consume[1].quantity == 1 and reward.consume[1].package == bahamut.inventoryLocation.KEYITEMS)
        assert(bahamut.item.SIGNED_AGREEMENT == 11000254)
        assert(quest.offers[1][bahamut.zone.MAELSTROM_COMMAND].Storm_Guincum.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.thePriceOfIntegrity.WALCHER)
        assert(quest.phases[1].markers[1] == bahamut.journalMarker.thePriceOfIntegrity.URIANGER)
        local trigger = quest.phases[1].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == 'Com0l1_Urianger_Trigger')
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(quest.phases[2].markers[1] == bahamut.journalMarker.thePriceOfIntegrity.WALCHER)
        assert(quest.phases[3].markers[1] == 11150003)
        assert(quest.phases[3].enpcs[1].icon == bahamut.questIcon.PLATE)
        local area = quest.contentAreas.familiar
        assert(area.content == contentName and area.actor == 'Com0l101' and
            area.contentZoneId == bahamut.zone.EASTERN_LA_NOSCEA and area.maxPartySize == 3)
        assert(bahamut.instance.lookup[contentName] == 'Eastern_La_Noscea/The_Price_of_Integrity')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer below level 22', function()
        local p = start(bahamut.zone.MAELSTROM_COMMAND, nil, 21)
        talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum')
            :expectNoDelegatedEvent('processEventGUINCUMStart'):expectEventFn('eventTalkExclusive')
        p:assertNoQuest(questId)
    end)

    it('does not offer the quest to a member of another company', function()
        local p = start(bahamut.zone.MAELSTROM_COMMAND, nil)
        p.last = p.player:sendChat('!setgc 2 11')
        p:expectSucceeded()
        talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum'):expectNoDelegatedEvent('processEventGUINCUMStart')
        p:assertNoQuest(questId)
    end)

    it('accepts at Guincum into Prog 0 at journal 0', function()
        local p = start(bahamut.zone.MAELSTROM_COMMAND, nil)
        talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum'):expectDelegatedEvent('processEventGUINCUMStart')
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('processEventGUINCUMEnd')
        p:assertHasQuest(questId):assertPhase(questId, 0):assertNoQuest(testingQuestId)
        assert(progOf(p) == 0, 'acceptance holds Prog 0, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(questId, bahamut.enpcClass.WALCHER, bahamut.questIcon.MAP)
    end)

    it('leaves no quest when Start is declined', function()
        local p = start(bahamut.zone.MAELSTROM_COMMAND, nil)
        talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum'):expectDelegatedEvent('processEventGUINCUMStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    for _, prog in ipairs({ 0, 10, 20 }) do
        it('repeats Guincum\'s reminder at Prog ' .. prog, function()
            local p = start(bahamut.zone.MAELSTROM_COMMAND, prog)
            talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum')
                :expectDelegatedEvent('processEvent_000'):expectNoDelegatedEvent('processEvent_050')
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == prog, 'the reminder holds the Prog, got ' .. tostring(progOf(p)))
        end)
    end

    it('repeats Walcher\'s reminder at Prog 10', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 10)
        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_010_1')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    it('sends the recruit from Walcher to Urianger', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 0)
        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_010')
            :expectNoDelegatedEvent('defaultTalkWithWalcher_001')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10, 'the briefing moves the Prog to 10, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, 'Com0l1_Urianger_Trigger')
        assert(p.app:scriptActorId(bahamut.zone.EASTERN_LA_NOSCEA, 'Gc_1500204') == 0, 'the trial has no Urianger talk row')
    end)

    it('does not arm or route the trigger outside Prog 10', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 20)
        p:assertPhase(questId, 2)
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Com0l1_Urianger_Trigger')
        p:trigger(actorIn(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Com0l1_Urianger_Trigger'), 'pushDefault', 'push')
            :expectNoDelegatedEvent('contentsJoinAskInBasaClass')
        p:assertPublicArea()
        assert(progOf(p) == 20)
    end)

    it('asks before Urianger\'s trial and enters the private copy', function()
        local p = enterTrial()
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10, 'entering the trial holds Prog 10, got ' .. tostring(progOf(p)))
        assert(p:findDirector(directorPath) ~= 0, 'the trial director should be the content area\'s own')
    end)

    -- A party member shares the trial director without holding the quest.
    it('closes the trial notice for a player without the quest', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, nil)
        local directorId = p:seedDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectEnd()
            :expectNoDelegatedEvent('questBaseRewardSeting')
        p:assertNoQuest(questId)
    end)

    -- The harness drives one character, so the party refusals are driven on the
    -- fixture's section handler with a mock that reports the refusal code.
    for _, case in ipairs(
        {
            { code = 'partyTooLarge',  textId = bahamut.gameMessage.CONTENT_MEMBER_LIMIT,       param = 3 },
            { code = 'memberNotReady', text = 'A party member is not ready to enter this duty.' },
        }) do
        it('refuses ' .. case.code .. ' at the trigger before the join ask', function()
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            local entry = quest.sections[2][bahamut.zone.EASTERN_LA_NOSCEA]['Com0l1_Urianger_Trigger']
            assert(entry ~= nil and type(entry.onPush) == 'function', 'the Prog 10 section must push the trigger')
            local sent = {}
            local ended = 0
            local player =
            {
                getPartyEntrants = function() return nil, case.code, 0x200 end,
                sendMessage = function(_, messageType, _, text)
                    sent[#sent + 1] = { messageType = messageType, text = text }
                end,
                sendGameMessage = function(_, _, textId, messageType, param)
                    sent[#sent + 1] = { messageType = messageType, textId = textId, param = param }
                end,
                endEvent = function() ended = ended + 1 end,
                runEventFunction = function(_, name)
                    error('a refused party must not reach ' .. tostring(name))
                end,
            }
            local oldGetWorldMaster = _G.getWorldMaster
            _G.getWorldMaster = function() return { actorId = 0x5FF80001 } end
            local ok, err = pcall(entry.onPush, player, {}, {})
            _G.getWorldMaster = oldGetWorldMaster
            assert(ok, err)
            assert(#sent == 1 and sent[1].messageType == bahamut.messageType.SYSTEM, 'the refusal prints one system line')
            assert(sent[1].text == case.text and sent[1].textId == case.textId and sent[1].param == case.param,
                'the refusal prints its own line')
            assert(ended == 1, 'the refusal ends the push event once')
        end)
    end

    -- The harness has no Limsa starter, so the aftermath is driven on the fixture's
    -- waiter with stubs that stop the run once the aftermath scene returns.
    for _, case in ipairs(
        {
            { name = 'Limsa Lominsa', town = bahamut.initialTown.LIMSA_LOMINSA, argument = 1 },
            { name = 'Gridania',      town = bahamut.initialTown.GRIDANIA,      argument = 0 },
        }) do
        it('passes recognition ' .. case.argument .. ' to the aftermath and journal for a ' .. case.name .. ' starter', function()
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            local delegated = {}
            local activeQuest = { updateENpcs = function() end }
            local player =
            {
                getQuest = function() return activeQuest end,
                getInitialTown = function() return case.town end,
                endEvent = function() end,
            }
            local globals =
            {
                dismissNowLoadingVeil = function() end,
                waitForSignal = function() end,
                kickEventContinue = function() end,
                callClientFunction = function(_, functionName, _, _, eventName, ...)
                    assert(functionName == 'delegateEvent')
                    delegated[#delegated + 1] = { name = eventName, args = { ... } }
                end,
            }
            local saved = {}
            for name, value in pairs(globals) do
                saved[name] = _G[name]
                _G[name] = value
            end

            local oldIsSameRun = bahamut.quest.isSameRun
            bahamut.quest.isSameRun = function() return #delegated == 0 end
            local ok, err = pcall(quest.onEventStarted, player, {}, 'noticeEvent')
            bahamut.quest.isSameRun = oldIsSameRun
            for name in pairs(globals) do
                _G[name] = saved[name]
            end

            assert(ok, err)
            assert(#delegated == 1 and delegated[1].name == 'processEvent_030', 'the waiter plays the aftermath')
            assert(#delegated[1].args == 1 and delegated[1].args[1] == case.argument,
                'the aftermath takes the recognition argument ' .. case.argument)
            local values = { quest.getJournalInformation(player, activeQuest) }
            assert(#values == 2 and values[1] == 0 and values[2] == case.argument,
                'the journal hides the agreement reward and carries the recognition flag')
        end)
    end

    -- The run finds its owner through the live player and area handles, not the mocks.
    it('binds the duty for its owner on the first content tick', function()
        local p = enterTrial()
        -- The content tick waits for the zone-in to complete.
        p.player:completeZoneIn()
        p:tickContentUpdate():drain()
        assert(gameMessageCount(p, bahamut.gameMessage.BOUND_BY_DUTY) == 1, 'the owner in the trial hears the bind line')
    end)

    it('stays in the open field when the join ask is declined', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 10)
        pushOn(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Com0l1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded():expectNoDelegatedEvent('processEvent_020')
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea()
        assert(progOf(p) == 10)
    end)

    it('returns to Urianger\'s post at Prog 20 on the win signal', function()
        local p = enterTrial()
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)

        p:driveSignal(winSignal)                -- resume signal -> kick park
        p:trigger(directorId, 'noticeEvent', 5) -- resume kick -> aftermath park
            :expectSucceeded()
            :expectDelegatedEvent('processEvent_030')
        local args = delegatedNumbers(p, 'processEvent_030')
        assert(#args == 1 and args[1] == 0, 'a Gridania starter is not recognized in the aftermath')
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1, 'the win toasts the objectives once')
        local unbound = gameMessageIndex(p, bahamut.gameMessage.UNBOUND_FROM_DUTY)
        local toast = gameMessageIndex(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE)
        local journal = gameMessageIndex(p, JOURNAL_UPDATED)
        assert(journal ~= nil, 'the win writes the journal line')
        assert(unbound < toast and toast < journal, 'the win prints the unbind line, the toast, then the journal line')

        p:assertPhase(questId, 2)
        assert(progOf(p) == 20, 'the win moves the Prog to 20, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.WALCHER, bahamut.questIcon.MAP)
        -- The return lands on the trigger, which Prog 20 no longer arms.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Com0l1_Urianger_Trigger')
    end)

    -- Abandoning and re-adding during the entry scene must not send the replacement in.
    it('keeps a run replaced during the trial entry scene out of the trial', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 10)
        pushOn(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Com0l1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent_020')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea()
        assert(p:findDirector(directorPath) == 0, 'the replaced run must not create the trial')
        assert(progOf(p) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p)))
    end)

    -- A replacement brought back to the trial step must not take the old run's win.
    it('does not advance a run replaced during the aftermath', function()
        local p = enterTrial()
        local directorId = p:findDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p.last = p.player:updateEvent(directorId, 5)
        p:assertWaitSignal(winSignal)
        p:driveSignal(winSignal)
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('processEvent_030')

        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 10)
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        assert(progOf(p) == 10, 'the replacement keeps Prog 10, got ' .. tostring(progOf(p)))
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 0, 'the old run must not unbind')
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0, 'the old run must not toast')
        assert(gameMessageCount(p, JOURNAL_UPDATED) == 0, 'the old run must not write the journal')
    end)

    -- A familiar killed in the open world is not the trial's: nothing waits on its signal.
    it('ignores a win signal raised outside the trial', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 10)
        p:driveSignal(winSignal)
        p:assertPhase(questId, 1):assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea()
        assert(progOf(p) == 10, 'a stray signal holds Prog 10, got ' .. tostring(progOf(p)))
    end)

    it('issues the agreement at Walcher once and moves to Prog 30', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 20)
        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the agreement should be announced once')
        p:assertPhase(questId, 3)
        assert(progOf(p) == 30, 'the agreement moves the Prog to 30, got ' .. tostring(progOf(p)))

        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_040_1')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held agreement is not issued again')
    end)

    -- Abandoning keeps the agreement, so a later run can reach Walcher already holding it.
    it('advances at Walcher without a second agreement when one is already held', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 20)
        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 30)

        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 20)
        -- A fresh run has no recorded milestone.
        p.player:seedCharVar('Quest[' .. questId .. ']Milestone:agreement:granted', 0)
        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held agreement is not issued again')
        assert(progOf(p) == 30, 'a held agreement still moves the Prog to 30, got ' .. tostring(progOf(p)))
    end)

    -- Closing a scene whose run was abandoned and re-added must leave the new run alone.
    it('leaves a run replaced during the agreement scene at Prog 0', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 20)
        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_040')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p:assertHasQuest(questId)
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'the replaced run must not issue the agreement')
        assert(progOf(p) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p)))
        p:assertPhase(questId, 0)

        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_010')
    end)

    it('reissues a missing agreement at Prog 30', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 30)
        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_040_1')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'a missing agreement should be reissued')
        assert(progOf(p) == 30)
    end)

    it('refuses the report at Guincum without the agreement', function()
        local p = start(bahamut.zone.MAELSTROM_COMMAND, 30)
        talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum')
            :expectDelegatedEvent('processEvent_000'):expectNoDelegatedEvent('processEvent_050')
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(questId)
        assert(progOf(p) == 30)
    end)

    -- Native coverage checks the agreement removal and the stored EXP; this case
    -- checks the one settled reply and the hand-off to the next quest.
    it('settles at Guincum with the agreement and opens Testing the Waters', function()
        local p = start(bahamut.zone.EASTERN_LA_NOSCEA, 20)
        talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, 'Q_Walcher'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 30)

        assert(p.player:gotoZone(bahamut.zone.MAELSTROM_COMMAND))
        talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum'):expectDelegatedEvent('processEvent_050')
        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(questId)
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        assert(expEarnedCount(p) == 1, 'the EXP grant must send one earned line')

        talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum'):expectDelegatedEvent('processEventGUINCUMStart')
        p:assertNoQuest(testingQuestId)
    end)

    describe('content script', function()
        local starterId = 0x100
        local familiarId = 0x4F000001
        local masterId = 0x5FF80001
        local contentName = 'SimpleContentCom0l101'

        -- One module load per case; each open() is a separate content area of the same starter.
        local function load()
            -- parked stands for the session's parked event wait, such as the quest's trial waiter.
            local rec = { ops = {}, spawns = {}, members = {}, parked = false }
            local familiars = {}

            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local familiar = { actorId = familiarId + #familiars }
                familiar.changeState = function(_, state)
                    rec.ops[#rec.ops + 1] = { tag = 'state', state = state }
                end
                familiars[#familiars + 1] = familiar
                return familiar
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

            local chunk, err = loadfile(contentPath)
            assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()

            local starter = { actorId = starterId, dead = false, privateArea = nil }
            starter.isDead = function(self) return self.dead end
            starter.getPrivateArea = function(self) return self.privateArea end
            local director = {}
            director.addMember = function(_, member)
                rec.members[#rec.members + 1] = member
            end
            director.startContentGroup = function()
                rec.ops[#rec.ops + 1] = { tag = 'group' }
            end

            -- Native area handles carry the area id; getPlayers() skips a dead player but
            -- does not check that the player is still inside the area.
            local function open(contentAreaId)
                local area = { contentAreaId = contentAreaId, runId = contentAreaId, players = { starter }, mobs = {} }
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
                area.sendGameMessage = function(self, owner, id, _, param, count)
                    rec.ops[#rec.ops + 1] = { tag = 'msg', owner = owner, id = id, param = param, count = count, area = self.contentAreaId }
                end
                area.sendGameMessageLocalizedDisplayName = function(self, owner, id, _, displayNameId)
                    rec.ops[#rec.ops + 1] = { tag = 'msg', owner = owner, id = id, param = displayNameId, localized = true, area = self.contentAreaId }
                end
                area.setQuestPhase = function(self, questActorId, phase)
                    rec.ops[#rec.ops + 1] = { tag = 'phase', questActorId = questActorId, phase = phase, area = self.contentAreaId }
                end
                -- Like native, a finish clears the session's parked waits only while the owner
                -- stands in this copy; the mock's `instance` stands in for the native instance id.
                area.contentFinished = function(self)
                    rec.ops[#rec.ops + 1] = { tag = 'finished', area = self.contentAreaId }
                    if starter.privateArea ~= nil and starter.privateArea.instance == self.contentAreaId then
                        rec.parked = false
                    end
                end

                local spawned = #familiars
                content.onCreate(starter, area, director)
                if #familiars > spawned then
                    area.mobs = { familiars[#familiars] }
                end

                starter.privateArea = { name = contentName, type = 0, instance = contentAreaId }
                return area
            end

            local first = open(1)
            return
            {
                rec = rec,
                area = first,
                starter = starter,
                director = director,
                familiar = familiars[1],
                content = content,
                open = open,
                tick = function(count, area)
                    for _ = 1, count or 1 do
                        content.onUpdate(starter, area or first)
                    end
                end,
            }
        end

        local function opsTagged(rec, tag, contentAreaId)
            local found = {}
            for _, op in ipairs(rec.ops) do
                if op.tag == tag and (contentAreaId == nil or op.area == contentAreaId) then
                    found[#found + 1] = op
                end
            end

            return found
        end

        local function expectFailure(w, eject)
            local phases = opsTagged(w.rec, 'phase')
            assert(#phases == 1 and phases[1].phase == 1 and
                phases[1].questActorId == bahamut.actorId.QUEST_MASK + questId,
                'a failure restores Urianger\'s journal phase once')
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

        -- An owner who left is not touched: no phase, unbind line, warp or win.
        local function expectSilentFinish(w, contentAreaId)
            assert(#opsTagged(w.rec, 'finished', contentAreaId) == 1, 'the area finishes once')
            assert(#opsTagged(w.rec, 'phase') == 0 and #opsTagged(w.rec, 'eject') == 0 and
                #opsTagged(w.rec, 'signal') == 0)
            for _, op in ipairs(opsTagged(w.rec, 'msg')) do
                assert(op.id ~= bahamut.gameMessage.UNBOUND_FROM_DUTY)
            end
        end

        local function timerLines(w, minutes)
            local found = 0
            for _, op in ipairs(opsTagged(w.rec, 'msg')) do
                if op.id == bahamut.gameMessage.TIME_REMAINING and op.param == minutes then
                    found = found + 1
                end
            end

            return found
        end

        it('spawns and rosters the familiar, then prints the objective before the bind line', function()
            local w = load()
            assert(#w.rec.spawns == 1 and w.rec.spawns[1] == bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.PEISTE_FAMILIAR_1)
            assert(#w.rec.members == 3 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director and
                w.rec.members[3] == w.familiar)
            assert(#opsTagged(w.rec, 'group') == 1)
            assert(opsTagged(w.rec, 'state')[1].state == bahamut.actorState.ACTIVE)

            w.tick()
            local messages = opsTagged(w.rec, 'msg')
            assert(#messages == 2 and messages[1].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[1].param == bahamut.displayName.PEISTE_FAMILIAR and messages[1].count == 1 and
                messages[2].id == bahamut.gameMessage.BOUND_BY_DUTY, 'the objective precedes the bind line')
        end)

        it('prints the timer line once, 4 s after the entry lines', function()
            local w = load()
            w.tick(4)
            assert(#opsTagged(w.rec, 'msg') == 2, 'the timer line waits 4 s after the entry lines')
            w.tick()
            local messages = opsTagged(w.rec, 'msg')
            assert(#messages == 3 and messages[3].id == bahamut.gameMessage.TIME_REMAINING and messages[3].param == 30,
                'the timer line follows the bind line')
            w.tick(30)
            assert(#opsTagged(w.rec, 'msg') == 3, 'the entry lines are sent once')
        end)

        -- The settle delay outlasts the timer delay, so even a kill on the second tick
        -- wins after the timer line.
        it('prints the timer line before the fastest win and none after it', function()
            local w = load()
            w.tick()
            w.area.mobs = {}
            w.tick(30)
            local timerAt, signalAt
            for index, op in ipairs(w.rec.ops) do
                if op.tag == 'msg' and op.id == bahamut.gameMessage.TIME_REMAINING then
                    assert(timerAt == nil, 'the timer line is sent once')
                    timerAt = index
                elseif op.tag == 'signal' then
                    signalAt = signalAt or index
                end
            end

            assert(timerAt ~= nil and signalAt ~= nil and timerAt < signalAt, 'the timer line precedes the win')
            assert(timerLines(w, 30) == 1)
        end)

        it('engages the recruit 3 s into the run', function()
            local w = load()
            w.tick(2)
            assert(#opsTagged(w.rec, 'engage') == 0, 'the familiar holds before the engage delay')
            w.tick()
            local engages = opsTagged(w.rec, 'engage')
            assert(#engages == 1 and engages[1].actor == familiarId and engages[1].target == starterId)
            w.tick(10)
            assert(#opsTagged(w.rec, 'engage') == 1, 'the familiar is sent once')
        end)

        it('prints no engage line across entry, engage, kill and win', function()
            local w = load()
            w.tick(5)
            assert(#opsTagged(w.rec, 'engage') == 1, 'the familiar is sent at the recruit')
            w.area.mobs = {}
            w.tick(10)
            assert(#opsTagged(w.rec, 'signal') == 1, 'the win goes out')
            for _, op in ipairs(opsTagged(w.rec, 'msg')) do
                assert(op.id ~= bahamut.gameMessage.MOB_ENGAGED and op.id ~= bahamut.gameMessage.MOB_GROUP_ENGAGED and
                    not op.localized, 'the duty prints no engage line')
            end
        end)

        it('reminds at 20, 10 and 5 minutes remaining once each', function()
            local w = load()
            w.tick(599)
            assert(timerLines(w, 30) == 1 and timerLines(w, 20) == 0, 'no reminder before 10 minutes elapse')
            w.tick()
            assert(timerLines(w, 20) == 1, 'the 20 minute reminder fires at 600 s')
            w.tick(599)
            assert(timerLines(w, 20) == 1 and timerLines(w, 10) == 0, 'no 10 minute reminder before 20 minutes elapse')
            w.tick()
            assert(timerLines(w, 10) == 1, 'the 10 minute reminder fires at 1200 s')
            w.tick(299)
            assert(timerLines(w, 10) == 1 and timerLines(w, 5) == 0, 'no 5 minute reminder before 25 minutes elapse')
            w.tick()
            assert(timerLines(w, 5) == 1, 'the 5 minute reminder fires at 1500 s')
            w.tick(299)
            assert(timerLines(w, 30) == 1 and timerLines(w, 20) == 1 and timerLines(w, 10) == 1 and timerLines(w, 5) == 1,
                'each reminder fires once')
            assert(#opsTagged(w.rec, 'phase') == 0, 'the reminders run out before the limit')
        end)

        it('sends no reminder once the win is out', function()
            local w = load()
            w.tick(590)
            w.area.mobs = {}
            w.tick(30)
            assert(#opsTagged(w.rec, 'signal') >= 1, 'the win goes out before 600 s')
            assert(timerLines(w, 20) == 0, 'a won duty prints no 20 minute reminder')
        end)

        it('raises the win after the settle delay and repeats it', function()
            local w = load()
            w.tick(3)
            w.area.mobs = {}
            w.tick(7)
            assert(#opsTagged(w.rec, 'signal') == 0, 'the win waits for the settle delay')
            w.tick()
            local signals = opsTagged(w.rec, 'signal')
            assert(#signals == 1 and signals[1].name == winSignal)
            w.tick(5)
            assert(#opsTagged(w.rec, 'signal') == 2, 'the win repeats until the waiter takes it')
            assert(#opsTagged(w.rec, 'phase') == 0 and #opsTagged(w.rec, 'finished') == 0,
                'the quest waiter owns the win teardown')

            -- A knockout after the win does not undo it, and the resend goes on.
            w.starter.dead = true
            w.tick(5)
            assert(#opsTagged(w.rec, 'phase') == 0)
            assert(#opsTagged(w.rec, 'signal') == 3)
        end)

        it('never reads an unapplied spawn as a win', function()
            local w = load()
            w.area.mobs = {}
            w.tick(10)
            assert(#opsTagged(w.rec, 'signal') == 0)
        end)

        it('fails without an eject when the recruit is knocked out', function()
            local w = load()
            w.tick(4)
            w.starter.dead = true
            w.tick(3)
            expectFailure(w, false)
        end)

        it('fails on a knockout in the aftermath before the win goes out', function()
            local w = load()
            w.tick(3)
            w.area.mobs = {}
            w.tick()
            w.starter.dead = true
            w.tick(30 * 60)
            expectFailure(w, false)
        end)

        it('still finishes at the limit after the win when the waiter never takes it', function()
            local w = load()
            w.tick(3)
            w.area.mobs = {}
            w.tick(8)
            assert(#opsTagged(w.rec, 'signal') == 1)
            w.starter.dead = true
            w.tick(30 * 60)
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'phase') == 1)
            assert(#opsTagged(w.rec, 'eject') == 0, 'a dead recruit is not warped')
        end)

        it('fails with an eject when the clock runs out', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#opsTagged(w.rec, 'phase') == 0)
            w.tick(2)
            expectFailure(w, true)
            local eject = opsTagged(w.rec, 'eject')[1]
            assert(eject.x == 1528.580 and eject.z == -1258.280)
        end)

        it('fails with an eject once on abort', function()
            local w = load()
            w.tick()
            w.content.onAbort(w.starter, w.area, w.director)
            w.content.onAbort(w.starter, w.area, w.director)
            expectFailure(w, true)
        end)

        it('finishes without touching an owner who returned out', function()
            local w = load()
            w.tick(4)
            w.starter.privateArea = nil
            -- A public talk opened after the return stays parked through the late finish.
            w.rec.parked = true
            w.tick(30 * 60 + 1)
            expectSilentFinish(w, 1)
            assert(w.rec.parked, 'the late finish keeps the public talk parked')

            local aborted = load()
            aborted.tick()
            aborted.starter.privateArea = nil
            aborted.content.onAbort(aborted.starter, aborted.area, aborted.director)
            expectSilentFinish(aborted, 1)
        end)

        it('keeps a run per area when an old attempt is still open', function()
            local w = load()
            w.tick(4)
            -- Return, then Urianger opens a second attempt before the first area ticks again.
            w.starter.privateArea = nil
            local second = w.open(2)
            assert(second.mobs[1].actorId == familiarId + 1)
            w.rec.parked = true

            -- The old area holds while the owner is inside the newer attempt, so its
            -- finish cannot reset that attempt's duty state.
            w.tick(5)
            assert(#opsTagged(w.rec, 'finished') == 0 and w.rec.parked, 'the newer waiter stays parked')
            assert(#opsTagged(w.rec, 'msg', 2) == 0, 'the old area leaves the new one alone')

            w.tick(3, second)
            local engages = opsTagged(w.rec, 'engage')
            assert(#engages == 2 and engages[2].actor == familiarId + 1)
            second.mobs = {}
            w.tick(8, second)
            w.tick()
            local signals = opsTagged(w.rec, 'signal')
            assert(#signals == 1 and signals[1].name == winSignal and w.rec.parked)

            -- The quest's win teardown finishes the newer area and changes zone.
            second:contentFinished()
            w.starter.privateArea = nil
            w.tick()
            assert(#opsTagged(w.rec, 'finished', 1) == 1 and #opsTagged(w.rec, 'finished') == 2)
            assert(#opsTagged(w.rec, 'phase') == 0 and #opsTagged(w.rec, 'eject') == 0)
        end)
    end)
end)

describe('Till Sea Swallows All official enlistment walkthrough', function()
    local questId = bahamut.quest.grandCompany.maelstrom.TILL_SEA_SWALLOWS_ALL
    local startEvent = 'processEventGuincamStart'
    local finishEvent = 'processEventGuincamEnd'
    local enlisted = 'Company 1; ranks: Maelstrom 11, Adder 0, Flames 0.'

    local function prerequisites(excluded)
        local completed = {}
        -- Seed the unported campaign quests and keep earlier officer offers out of this route.
        for _, base in ipairs({ 111400, 111600, 111800 }) do
            for step = 1, 6 do
                if base + step ~= excluded then
                    completed[#completed + 1] = base + step
                end
            end
        end

        return completed
    end

    local function start(level, excluded, classId)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.MAELSTROM_COMMAND,
                mainSkill = classId or 3,
                level = level or 25,
                completed = prerequisites(excluded),
                gmLevel = 3,
            })
        p.officer = p.app:scriptActorId(bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum')
        assert(p.officer ~= 0, 'the production officer spawn must exist')
        return p
    end

    local function talk(p)
        return p:trigger(p.officer, 'talkDefault', 'talk'):expectSucceeded()
    end

    local function standing(p)
        p.last = p.player:sendChat('!setgc')
        p:expectSucceeded()
        for index = 1, #p.last.clientSends do
            local send = p.last.clientSends[index]
            if send.opcode == 0x0003 then
                local out = {}
                for i = 0x24 + 1, #send.payload do
                    if send.payload[i] == 0 then
                        break
                    end

                    out[#out + 1] = string.char(send.payload[i])
                end

                return table.concat(out)
            end
        end

        error('the !setgc echo was not sent')
    end

    local function assertPromotionQuote(p)
        -- 0x0130 parameters start at 0x49: rank 11, next rank 13, affordable true, admissible true.
        -- src/common/protocol/game/support/lua_params.h: true is tag 0x03.
        local expected = { 0, 0, 0, 0, 11, 0, 0, 0, 0, 13, 3, 3, 15 }
        for index = 1, #p.last.clientSends do
            local send = p.last.clientSends[index]
            if send.opcode == 0x0130 then
                for offset, value in ipairs(expected) do
                    assert(send.payload[0x49 + offset] == value, 'the production promotion quote must admit rank 11')
                end

                return
            end
        end

        error('the promotion quote was not sent')
    end

    it('enlists through the production officer and admits promotion without paying twice', function()
        local p = start()
        talk(p):expectDelegatedEvent(startEvent):assertNoQuest(questId)
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent(finishEvent):expectOpcode(0x0194)
            :assertNoQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(standing(p) == enlisted, 'official enlistment must set company and rank 11')
        talk(p):expectNoDelegatedEvent(startEvent):expectEventFn('eventTalkWelcome')
        p:advanceEvent():expectSucceeded():expectEventFn('eventTalkJoined')
        assertPromotionQuote(p)
        p:advanceEvent(0):expectSucceeded():expectEventFn('eventTalkJoinedOnly')
        p:advanceEvent():expectSucceeded():expectEventFn('eventTalkStepBreak')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(standing(p) == enlisted, 'duplicate talk must preserve rank 11')
    end)

    it('keeps a declined enlistment unchanged and offers it again', function()
        local p = start()
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(0):expectSucceeded():expectEnd():expectNoDelegatedEvent(finishEvent):assertNoQuest(questId)
        assert(standing(p) == 'Company 0; ranks: Maelstrom 0, Adder 0, Flames 0.')
        talk(p):expectDelegatedEvent(startEvent)
    end)

    for _, missing in ipairs({ 111405, 111605, 111805, 111406 }) do
        it('requires completed prerequisite ' .. missing, function()
            local p = start(25, missing)
            talk(p):expectNoDelegatedEvent(startEvent):assertNoQuest(questId)
        end)
    end

    it('requires level 25', function()
        local below = start(24)
        talk(below):expectNoDelegatedEvent(startEvent):assertNoQuest(questId)
    end)

    it('requires a combat class', function()
        local crafter = start(25, nil, 29)
        talk(crafter):expectNoDelegatedEvent(startEvent):assertNoQuest(questId)
    end)

    it('refuses a replaced run and lets the accepted replacement retry', function()
        local p = start()
        p.last = p.player:sendChat('!quest add ' .. questId)
        p:expectSucceeded():assertHasQuest(questId)
        talk(p):expectDelegatedEvent(startEvent)
        p.last = p.player:sendChat('!quest remove ' .. questId)
        p:expectSucceeded():assertNoQuest(questId)
        p.last = p.player:sendChat('!quest add ' .. questId)
        p:expectSucceeded():assertHasQuest(questId)
        p:advanceEvent(1):expectSucceeded():expectEnd():expectNoDelegatedEvent(finishEvent):assertHasQuest(questId)
        assert(standing(p) == 'Company 0; ranks: Maelstrom 0, Adder 0, Flames 0.')
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent(finishEvent):assertNoQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(standing(p) == enlisted)
    end)
end)


describe('Engineering Victory walkthrough', function()
    local questId = bahamut.quest.grandCompany.maelstrom.ENGINEERING_VICTORY
    local prerequisite = bahamut.quest.grandCompany.maelstrom.SEALS_FOR_THE_WHORL
    local questPath = 'scripts/quests/grand_company/maelstrom/04_Engineering_Victory.lua'
    local contentPath = 'scripts/instances/quests/Eastern_La_Noscea/Engineering_Victory.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0l401'
    local contentName = 'SimpleContentCom0l401'
    local progName = 'Quest[' .. questId .. ']Prog'
    local milestoneName = 'Quest[' .. questId .. ']Milestone:completion:event'
    local entryName = 'Com0l4_Battle_Entry'
    local gladeEntryName = 'Com0l4_Glade_Entry'
    local gladeExitName = 'Com0l4_Glade_Privarea_Exit'
    local fieldPost = { x = 983.920, y = 64.457, z = -1566.650 }
    local failEject = { x = 983.920, y = 64.329, z = -1554.650, rot = 3.142 }
    local gladePost = { x = 1350.380, y = 221.919, z = 1351.410 }
    local pastArea = 'PrivateAreaMasterPast'
    local gladeType = 1
    local joinAsk = 'instanceAreaJoinAskInBasaClass'
    local dutyAsk = 'contentsJoinAskInBasaClass'
    local transceiver = bahamut.item.MAGITEK_TRANSCEIVER
    local journalByProg = { [0] = 0, [10] = 0, [20] = 1, [30] = 2, [40] = 3 }
    local sealItem = 1000201
    local OBTAIN_ITEM = 25246
    -- The engine projects every journal write as this line.
    local JOURNAL_UPDATED = 25116
    local bestiarius = bahamut.displayName.IMPERIAL_BESTIARIUS_3280017
    local triarius = bahamut.displayName.IMPERIAL_TRIARIUS_3280019
    local veles = bahamut.displayName.IMPERIAL_VELES_3280022
    -- Production wave members 100..104 in the first instance slot.
    local waveBase = 1073741824 + bahamut.zone.EASTERN_LA_NOSCEA * 524288 + 0x40000 + 100
    local waveMembers = { { 0, 1 }, { 2, 3 }, { 4 } }
    -- The win waits 6 content ticks after the tick that sees the veles defeated.
    local winDelayTicks = 6

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- opts: withoutPrerequisite, level, mainSkill, prog, zoneId, privateArea, privateAreaType, completed.
    local function start(opts)
        opts = opts or {}
        local completed =
        {
            bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY,
            bahamut.quest.grandCompany.maelstrom.TESTING_THE_WATERS,
        }
        if not opts.withoutPrerequisite then completed[#completed + 1] = prerequisite end

        for _, id in ipairs(opts.completed or {}) do completed[#completed + 1] = id end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = opts.zoneId or bahamut.zone.MAELSTROM_COMMAND,
                privateArea = opts.privateArea,
                privateAreaType = opts.privateAreaType,
                mainSkill = opts.mainSkill or 3,
                level = opts.level or 22,
                completed = completed,
                quests = opts.prog ~= nil and { { id = questId, phase = journalByProg[opts.prog] } } or nil,
                gmLevel = 3,
            })
        chat(p, '!setgc 1 127')
        chat(p, '!setgc 0 0')
        if opts.prog ~= nil then
            p.player:seedCharVar(progName, opts.prog)
        end

        return p
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
    end

    local function heldTransceivers(p)
        return p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, transceiver)
    end

    local function moveTo(p, zone, x, y, z)
        assert(p.player:gotoZone(zone, x or 0.000, y or 0.000, z or 0.000))
        p.player:completeZoneIn()
    end

    local function actorIn(p, zone, name, privateAreaName, privateAreaType)
        local actorId = p.app:scriptActorId(zone, name, privateAreaName, privateAreaType)
        assert(actorId ~= 0, name .. ' must have a production spawn')
        return actorId
    end

    local function talkTo(p, zone, name, privateAreaName, privateAreaType)
        return p:trigger(actorIn(p, zone, name, privateAreaName, privateAreaType), 'talkDefault', 'talk'):expectSucceeded()
    end

    local function talkInGlade(p, name)
        return talkTo(p, bahamut.zone.COERTHAS_EASTERN_LOWLANDS, name, pastArea, gladeType)
    end

    local function officer(p)
        return talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum')
    end

    local function accept(p)
        officer(p):expectDelegatedEvent('processEventGUINCUMStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(progOf(p) == 10)
    end

    local function pushEntry(p)
        moveTo(p, bahamut.zone.EASTERN_LA_NOSCEA, fieldPost.x, fieldPost.y, fieldPost.z)
        local entry = p.app:scriptActorId(bahamut.zone.EASTERN_LA_NOSCEA, entryName)
        assert(entry ~= 0, 'the field entry must be a production actor')
        return p:trigger(entry, 'pushDefault', 'push')
    end

    local function enterBattle(p)
        pushEntry(p):expectSucceeded():expectDelegatedEvent(dutyAsk)
        p:advanceEvent(1):expectSucceeded():assertPrivateArea(contentName, 1)
        local director = p:findDirector(directorPath)
        assert(director ~= 0, 'entry must create the retail director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
        p.player:completeZoneIn()
    end

    local function killWave(p, wave)
        for _, member in ipairs(wave) do
            local actorId = waveBase + member
            assert(p.app:mobPosition(actorId) ~= nil, 'the private wave must spawn its real combatants')
            p:damageMob(actorId, 999999)
            assert(p.app:mobAIState(actorId) == 'Dead', 'the owned enemy must die before advancing')
        end
    end

    -- The last tick sees the veles defeated and starts the win hold.
    local function clearWaves(p, beforeLastWave)
        for index, wave in ipairs(waveMembers) do
            p:tickContentUpdate():drain()
            if index == 3 and beforeLastWave then
                beforeLastWave()
            end

            killWave(p, wave)
            p:tickContentUpdate():drain()
        end
    end

    local function holdWin(p)
        for _ = 1, winDelayTicks - 1 do
            p:tickContentUpdate():drain()
            p:assertPrivateArea(contentName, 1)
            assert(progOf(p) == 10, 'the win waits out its hold after the last kill')
        end

        p:tickContentUpdate():drain()
    end

    local function winBattle(p)
        enterBattle(p)
        clearWaves(p)
        holdWin(p)
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea():assertPhase(questId, 1)
        assert(progOf(p) == 20, 'only the cleared private waves earn the battle receipt')
        assert(heldTransceivers(p) == 1, 'the win grants the transceiver')
        p.player:completeZoneIn()
        p:assertQuestEnpc(questId, bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, bahamut.questIcon.MAP)
    end

    local function moveToGlade(p)
        moveTo(p, bahamut.zone.COERTHAS_EASTERN_LOWLANDS, gladePost.x, gladePost.y, gladePost.z)
    end

    local function pushGlade(p)
        local entry = p.app:scriptActorId(bahamut.zone.COERTHAS_EASTERN_LOWLANDS, gladeEntryName)
        assert(entry ~= 0, 'the glade entry must be a production actor')
        return p:trigger(entry, 'pushDefault', 'push')
    end

    local function enterGlade(p)
        moveToGlade(p)
        pushGlade(p):expectSucceeded():expectDelegatedEvent(joinAsk):expectNoDelegatedEvent(dutyAsk)
        p:advanceEvent(1):expectSucceeded()
            :assertZone(bahamut.zone.COERTHAS_EASTERN_LOWLANDS):assertPrivateArea(pastArea, gladeType)
        p.player:completeZoneIn()
    end

    local function messageCount(p, opcode, offset, textId)
        local count = 0
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            if (opcode == nil and packet.opcode >= 0x0166 and packet.opcode <= 0x0168 or packet.opcode == opcode) and
                packet.payload[offset + 1] + packet.payload[offset + 2] * 256 == textId then
                count = count + 1
            end
        end

        return count
    end

    local function settlementLines(p)
        return messageCount(p, 0x0139, 0x2E, 33935) + messageCount(p, nil, 0x04, 25086) +
            messageCount(p, nil, 0x04, OBTAIN_ITEM)
    end

    -- The numeric arguments after a delegated event name on its 0x0130 packet, up to the 0x0F terminator.
    local function delegatedNumbers(p, name)
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local payload = sends[index].payload
            if sends[index].opcode == 0x0130 then
                for at = 1, #payload - #name - 1 do
                    local matched = payload[at] == 0x02 and payload[at + #name + 1] == 0
                    for offset = 1, #name do
                        matched = matched and payload[at + offset] == string.byte(name, offset)
                    end

                    if matched then
                        local values = {}
                        local cursor = at + #name + 2
                        while payload[cursor] ~= nil and payload[cursor] ~= 0x0F do
                            local tag = payload[cursor]
                            if tag == 0x00 or tag == 0x01 then
                                values[#values + 1] = ((payload[cursor + 1] * 0x100 + payload[cursor + 2]) * 0x100 +
                                    payload[cursor + 3]) * 0x100 + payload[cursor + 4]
                                cursor = cursor + 5
                            elseif tag == 0x0C then
                                values[#values + 1] = payload[cursor + 1]
                                cursor = cursor + 2
                            elseif tag == 0x1B then
                                values[#values + 1] = payload[cursor + 1] * 0x100 + payload[cursor + 2]
                                cursor = cursor + 3
                            else
                                error(name .. ' must carry only numeric arguments, got tag ' .. tostring(tag))
                            end
                        end

                        return values
                    end
                end
            end
        end

        error(name .. ' was not delegated')
    end

    -- World master lines ride 0x0166-0x0168 with the text id at payload 0x04; display-id
    -- sender lines ride 0x0161-0x0165 with the display id at 0x00 and the text id at 0x08.
    local function dutyLines(p)
        local lines = {}
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            local payload = packet.payload
            if packet.opcode >= 0x0161 and packet.opcode <= 0x0165 then
                lines[#lines + 1] =
                {
                    textId = payload[0x09] + payload[0x0A] * 0x100,
                    displayId = payload[1] + payload[2] * 0x100 + payload[3] * 0x10000 + payload[4] * 0x1000000,
                }
            elseif packet.opcode >= 0x0166 and packet.opcode <= 0x0168 then
                lines[#lines + 1] = { textId = payload[5] + payload[6] * 0x100 }
            end
        end

        return lines
    end

    local function lineCount(lines, textId, displayId)
        local count = 0
        for _, line in ipairs(lines) do
            if line.textId == textId and (displayId == nil or line.displayId == displayId) then
                count = count + 1
            end
        end

        return count
    end

    -- Each expected { textId[, displayId] } is sent exactly once, in the listed order.
    local function expectDutyLines(p, expected, step)
        local lines = dutyLines(p)
        local at = 0
        for _, want in ipairs(expected) do
            local count = lineCount(lines, want[1], want[2])
            assert(count == 1, step .. ': text ' .. want[1] .. ' must be sent once, got ' .. count)
            local found
            for index = at + 1, #lines do
                if lines[index].textId == want[1] and (want[2] == nil or lines[index].displayId == want[2]) then
                    found = index
                    break
                end
            end

            assert(found, step .. ': text ' .. want[1] .. ' must follow the previous line')
            at = found
        end

        return lines
    end

    -- The quest's journal item parameter, read against the live key item package.
    local function journalItem(p)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local values =
        {
            quest.getJournalInformation(
                {
                    getItemPackage = function(_, package)
                        return
                        {
                            hasItem = function(_, itemId) return p.player:itemCount(package, itemId) > 0 end,
                        }
                    end,
                }),
        }
        assert(#values == 1, 'the journal takes one item parameter, got ' .. #values)
        return values[1]
    end

    local function deliver(p)
        talkInGlade(p, 'Gc_1060011'):expectDelegatedEvent('processEvent_015')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.COERTHAS_EASTERN_LOWLANDS):assertPublicArea():assertPhase(questId, 3)
        assert(progOf(p) == 40, 'the delivery moves the Prog to 40')
        p.player:completeZoneIn()
    end

    local function readyToFinish(opts)
        local p = start(opts)
        accept(p)
        p:assertPhase(questId, 0)
        assert(journalItem(p) == 0, 'the journal lists no transceiver before the battle')
        winBattle(p)
        assert(journalItem(p) == 1, 'the journal lists the transceiver after the battle')
        moveTo(p, bahamut.zone.MAELSTROM_COMMAND)
        officer(p):expectDelegatedEvent('processEvent_010')
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held transceiver is not granted again')
        p:advanceEvent():expectSucceeded():assertPhase(questId, 2)
        assert(progOf(p) == 30 and heldTransceivers(p) == 1, 'Guincum hands the transceiver back')
        assert(journalItem(p) == 1, 'the journal lists the transceiver on the way to the glade')
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, gladeEntryName)
        p:assertQuestEnpc(questId, bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, bahamut.questIcon.NONE)
        enterGlade(p)
        p:assertQuestEnpc(questId, bahamut.enpcClass.EBRELNAUX, bahamut.questIcon.MAP)
        deliver(p)
        assert(heldTransceivers(p) == 0 and journalItem(p) == 0, 'the delivery removes the transceiver')
        p:assertQuestEnpc(questId, bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, bahamut.questIcon.PLATE)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, gladeEntryName)
        moveTo(p, bahamut.zone.MAELSTROM_COMMAND)
        return p
    end

    -- sqrwa carries the EXP, 1, then the calibrated reward slot selectors 1 and 5.
    local function expectRewardWindow(p)
        p:expectDelegatedEvent('sqrwa'):assertHasQuest(questId)
        local args = delegatedNumbers(p, 'sqrwa')
        assert(table.concat(args, ',') == '1541,1,1,5', 'sqrwa must carry 1541,1,1,5, got ' .. table.concat(args, ','))
        assert(settlementLines(p) == 0, 'the reward window opens before settlement')
        assert(progOf(p) == 40)
    end

    local function finalTalk(p)
        return officer(p):expectDelegatedEvent('processEvent_020'):expectNoDelegatedEvent('sqrwa')
    end

    local function finish(p, followUpOffered)
        finalTalk(p)
        p:advanceEvent():expectSucceeded()
        expectRewardWindow(p)
        p:advanceEvent():expectSucceeded():expectEnd():expectNoDelegatedEvent('sqrwa'):assertNoQuest(questId)
        if not followUpOffered then
            p:expectQuestGraphic(p.app:scriptActorId(bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum'), bahamut.questGraphic.NONE)
        end

        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'settlement must grant EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'settlement must complete once')
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 1, 'settlement must award the Storm Seals once')
    end

    local function sectionFor(quest, prog, zone, name)
        for _, section in ipairs(quest.sections) do
            if section.check(nil, prog) and section[zone] and section[zone][name] then
                return section[zone][name]
            end
        end
    end

    local function findRow(phase, name)
        for _, row in ipairs(phase.enpcs) do
            if type(row) == 'table' and (row.uniqueId == name or row.enpc == name) then
                return row
            end
        end
    end

    -- Runs one fixture handler with the listed globals swapped in, restoring them after.
    local function withGlobals(globals, fn, ...)
        local saved = {}
        for name, value in pairs(globals) do
            saved[name] = _G[name]
            _G[name] = value
        end

        local ok, err = pcall(fn, ...)
        for name in pairs(globals) do
            _G[name] = saved[name]
        end

        assert(ok, err)
    end

    it('declares native EXP, 500 Storm Seals, a party field battle and its retail rows', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1541)
        assert(reward.seal_company == bahamut.grandCompany.MAELSTROM and reward.seal_amount == 500)
        assert(reward.consume == nil and reward.items == nil, 'the transceiver is removed by script, not consumed')
        local field = quest.contentAreas.field
        assert(field.maxPartySize == 3 and field.actor == 'Com0l401' and field.content == contentName)
        assert(field.contentZoneId == bahamut.zone.EASTERN_LA_NOSCEA)
        assert(bahamut.instance.lookup[contentName] == 'Eastern_La_Noscea/Engineering_Victory')
        local offer = quest.offers[1]
        assert(offer.priority == bahamut.questPriority.OFFER)
        assert(offer[bahamut.zone.MAELSTROM_COMMAND].Storm_Guincum.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        for _, case in ipairs({ { 0, entryName }, { 2, gladeEntryName } }) do
            local row = findRow(quest.phases[case[1]], case[2])
            assert(row ~= nil, 'phase ' .. case[1] .. ' must arm ' .. case[2])
            assert(row.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and row.icon == bahamut.questIcon.HIDE)
            assert(row.push == true and row.talk == false)
        end

        assert(findRow(quest.phases[1], gladeEntryName) == nil and findRow(quest.phases[3], gladeEntryName) == nil,
            'the glade entry is armed at Prog 30 only')
        assert(findRow(quest.phases[1], bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM).icon == bahamut.questIcon.MAP)
        assert(findRow(quest.phases[2], bahamut.enpcClass.EBRELNAUX).icon == bahamut.questIcon.MAP)
        assert(findRow(quest.phases[3], bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM).icon == bahamut.questIcon.PLATE)
        local markers = bahamut.journalMarker.engineeringVictory
        assert(quest.phases[0].markers[1] == markers.BATTLE_ENTRY and markers.BATTLE_ENTRY == 11150301)
        assert(quest.phases[1].markers[1] == markers.GUINCUM and markers.GUINCUM == 11150302)
        assert(quest.phases[2].markers[1] == markers.GLADE_ENTRY and markers.GLADE_ENTRY == 11150304)
        assert(quest.phases[3].markers[1] == markers.GUINCUM)
        assert(next(quest.phases[4]) == nil and quest.phases[5] == nil, 'completion lands on journal phase 4')
    end)

    -- A player from Upper La Noscea pushes the seam post before the crossing flips the zone id.
    it('routes the field entry under both seam zone keys at Prog 10 only', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local eastern = sectionFor(quest, 10, bahamut.zone.EASTERN_LA_NOSCEA, entryName)
        local upper = sectionFor(quest, 10, bahamut.zone.UPPER_LA_NOSCEA, entryName)
        assert(eastern ~= nil and type(eastern.onPush) == 'function', 'Eastern La Noscea must push the field entry')
        assert(upper ~= nil and upper.onPush == eastern.onPush, 'Upper La Noscea must push the same field entry')
        for _, prog in ipairs({ 0, 20, 30, 40 }) do
            assert(sectionFor(quest, prog, bahamut.zone.EASTERN_LA_NOSCEA, entryName) == nil and
                sectionFor(quest, prog, bahamut.zone.UPPER_LA_NOSCEA, entryName) == nil,
                'Prog ' .. prog .. ' must not route the field entry')
        end
    end)

    it('lists the transceiver in the journal only while it is held', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        for _, held in ipairs({ true, false }) do
            local asked = {}
            local player =
            {
                getItemPackage = function(_, package)
                    return
                    {
                        hasItem = function(_, itemId)
                            asked[#asked + 1] = { package = package, itemId = itemId }
                            return held
                        end,
                    }
                end,
            }
            local values = { quest.getJournalInformation(player) }
            assert(#values == 1 and values[1] == (held and 1 or 0), 'the journal item parameter is numeric 1 or 0')
            assert(#asked == 1 and asked[1].package == bahamut.inventoryLocation.KEYITEMS and asked[1].itemId == transceiver)
        end
    end)

    it('refuses the offer without Seals for the Whorl', function()
        local p = start({ withoutPrerequisite = true })
        officer(p):expectNoDelegatedEvent('processEventGUINCUMStart'):assertNoQuest(questId)
    end)

    it('refuses the offer below level 22', function()
        local p = start({ level = 21 })
        officer(p):expectNoDelegatedEvent('processEventGUINCUMStart'):assertNoQuest(questId)
    end)

    it('refuses the offer to a Disciple of the Hand', function()
        local p = start({ mainSkill = 29 })
        officer(p):expectNoDelegatedEvent('processEventGUINCUMStart'):assertNoQuest(questId)
    end)

    it('refuses the offer to another company', function()
        local p = start()
        chat(p, '!setgc 2 11')
        officer(p):expectNoDelegatedEvent('processEventGUINCUMStart'):assertNoQuest(questId)
    end)

    -- It Kills with Fire offers on the same officer to an enlisted level-30 member.
    it('offers Engineering Victory over It Kills with Fire to an enlisted member', function()
        local p = start({ level = 30 })
        chat(p, '!setgc 1 11')
        accept(p)
        p:assertNoQuest(bahamut.quest.grandCompany.maelstrom.IT_KILLS_WITH_FIRE_LIMSA_LOMINSA)
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('leaves no quest when the orders answer ' .. answer, function()
            local p = start()
            officer(p):expectDelegatedEvent('processEventGUINCUMStart')
            p:advanceEvent(answer):expectSucceeded():expectEnd():assertNoQuest(questId)
        end)
    end

    it('arms the hidden field trigger at Prog 10 on journal phase 0', function()
        local p = start()
        accept(p)
        p:assertPhase(questId, 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, gladeEntryName)
    end)

    it('retries the orders for a run left at Prog 0', function()
        local p = start({ prog = 0 })
        officer(p):expectDelegatedEvent('processEventGUINCUMStart'):expectNoDelegatedEvent('processEvent_000_1')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 10, 'the retried orders move the Prog to 10')
    end)

    it('repeats Guincum\'s orders at Prog 10', function()
        local p = start()
        accept(p)
        officer(p):expectDelegatedEvent('processEvent_000_1'):expectNoDelegatedEvent('processEventGUINCUMStart')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    it('does not arm or route the field trigger outside Prog 10', function()
        local p = start({ prog = 20 })
        p:assertPhase(questId, 1)
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, entryName)
        pushEntry(p):expectNoDelegatedEvent(dutyAsk)
        p:assertPublicArea()
        assert(progOf(p) == 20)
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('stays in the open field when the join ask answers ' .. answer, function()
            local p = start()
            accept(p)
            pushEntry(p):expectSucceeded():expectDelegatedEvent(dutyAsk)
            p:advanceEvent(answer):expectSucceeded():expectNoDelegatedEvent('questBaseRewardSeting')
            p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea()
            assert(p:findDirector(directorPath) == 0, 'a declined ask must not create the director')
            assert(progOf(p) == 10)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        end)
    end

    -- The push circle is the engine's, so the script's own gates are driven on the fixture.
    it('ignores a field push off the post, by a knocked-out player or from a private area', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local push = sectionFor(quest, 10, bahamut.zone.EASTERN_LA_NOSCEA, entryName).onPush
        for _, case in ipairs(
            {
                { name = '14 yalms east',  dx = 14.1, dz = 0 },
                { name = '14 yalms south', dx = 0,    dz = -14.1 },
                { name = 'knocked out',    dx = 0,    dz = 0,    dead = true },
                { name = 'private area',   dx = 0,    dz = 0,    privateArea = { name = pastArea, type = 1 } },
            }) do
            local ended = 0
            local player =
            {
                isDead = function() return case.dead == true end,
                getPrivateArea = function() return case.privateArea end,
                getPos = function()
                    return { [0] = fieldPost.x + case.dx, [1] = fieldPost.y, [2] = fieldPost.z + case.dz, [3] = 0 }
                end,
                endEvent = function() ended = ended + 1 end,
            }
            withGlobals(
                {
                    callClientFunction = function(_, _, _, _, name)
                        error(case.name .. ' must not reach ' .. tostring(name))
                    end,
                }, push, player, {}, { isValid = function() return true end })
            assert(ended == 1, case.name .. ' ends the push event once')
        end
    end)

    -- The harness drives one character, so the party refusals are driven on the
    -- fixture's section handler with a mock that reports the refusal code.
    for _, case in ipairs(
        {
            { code = 'partyTooLarge',  textId = bahamut.gameMessage.CONTENT_MEMBER_LIMIT,       param = 3 },
            { code = 'memberNotReady', text = 'A party member is not ready to enter this duty.' },
        }) do
        it('refuses ' .. case.code .. ' at the field entry before the join ask', function()
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            local entry = sectionFor(quest, 10, bahamut.zone.EASTERN_LA_NOSCEA, entryName)
            assert(entry ~= nil and type(entry.onPush) == 'function', 'the Prog 10 section must push the field entry')
            local sent = {}
            local ended = 0
            local player =
            {
                getPos = function() return { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z } end,
                isDead = function() return false end,
                getPrivateArea = function() return nil end,
                getPartyEntrants = function() return nil, case.code, 0x200 end,
                sendMessage = function(_, messageType, _, text)
                    sent[#sent + 1] = { messageType = messageType, text = text }
                end,
                sendGameMessage = function(_, _, textId, messageType, param)
                    sent[#sent + 1] = { messageType = messageType, textId = textId, param = param }
                end,
                endEvent = function() ended = ended + 1 end,
            }
            withGlobals(
                {
                    getWorldMaster = function() return { actorId = 0x5FF80001 } end,
                    callClientFunction = function(_, _, _, _, name)
                        error('a refused party must not reach ' .. tostring(name))
                    end,
                }, entry.onPush, player, {}, {})
            assert(#sent == 1 and sent[1].messageType == bahamut.messageType.SYSTEM, 'the refusal prints one system line')
            assert(sent[1].text == case.text and sent[1].textId == case.textId and sent[1].param == case.param,
                'the refusal prints its own line')
            assert(ended == 1, 'the refusal ends the push event once')
        end)
    end

    it('retries an interrupted field join prompt', function()
        local p = start()
        accept(p)
        pushEntry(p):expectSucceeded():expectDelegatedEvent(dutyAsk)
        chat(p, '!release')
        p:assertPublicArea()
        assert(progOf(p) == 10)
        enterBattle(p)
    end)

    it('prints the objective, bind and timer lines across the three waves with no engage line', function()
        local p = start()
        accept(p)
        enterBattle(p)

        -- The 2011 runs show no engage or defeated line on any tick (bT5iqBUgjuI 5:35-6:41, BgDBvne06_s 3:57-4:48).
        local function tick(step)
            p:tickContentUpdate():drain()
            local lines = dutyLines(p)
            for _, textId in ipairs(
                {
                    bahamut.gameMessage.MOB_GROUP_ENGAGED,
                    bahamut.gameMessage.MOB_ENGAGED,
                    bahamut.gameMessage.MOB_GROUP_DEFEATED,
                    bahamut.gameMessage.MOB_DEFEATED,
                }) do
                assert(lineCount(lines, textId) == 0, step .. ': text ' .. textId .. ' must not be sent')
            end

            return lines
        end

        local lines = tick('entry')
        expectDutyLines(p,
            {
                { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP },
                { bahamut.gameMessage.BOUND_BY_DUTY },
            }, 'entry')
        assert(lineCount(lines, bahamut.gameMessage.TIME_REMAINING) == 0, 'the timer line trails the objective')
        for _ = 2, 8 do
            lines = tick('before the timer')
            assert(lineCount(lines, bahamut.gameMessage.TIME_REMAINING) == 0, 'no timer line before 8 s')
        end

        tick('timer')
        expectDutyLines(p, { { bahamut.gameMessage.TIME_REMAINING } }, 'timer')

        killWave(p, waveMembers[1])
        tick('wave 1 cleared')
        expectDutyLines(p, { { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP } }, 'wave 1 cleared')
        lines = tick('wave 2')
        assert(lineCount(lines, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP) == 0, 'wave 2 objective is sent once')

        killWave(p, waveMembers[2])
        tick('wave 2 cleared')
        expectDutyLines(p, { { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP } }, 'wave 2 cleared')
        lines = tick('wave 3')
        assert(lineCount(lines, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP) == 0, 'wave 3 objective is sent once')

        killWave(p, waveMembers[3])
        for step = 1, winDelayTicks do
            lines = tick('hold ' .. step)
            for _, textId in ipairs(
                {
                    bahamut.gameMessage.UNBOUND_FROM_DUTY,
                    JOURNAL_UPDATED,
                    bahamut.gameMessage.OBTAIN_KEY_ITEM,
                    bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE,
                }) do
                assert(lineCount(lines, textId) == 0, 'hold ' .. step .. ': text ' .. textId .. ' waits for the win')
            end

            p:assertPrivateArea(contentName, 1)
            assert(progOf(p) == 10)
        end

        tick('win')
        expectDutyLines(p,
            {
                { bahamut.gameMessage.UNBOUND_FROM_DUTY },
                { JOURNAL_UPDATED },
                { bahamut.gameMessage.OBTAIN_KEY_ITEM },
                { bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE },
            }, 'win')
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea():assertPhase(questId, 1)
        assert(progOf(p) == 20 and heldTransceivers(p) == 1)
    end)

    it('does not credit a replacement quest from the abandoned battle', function()
        local p = start()
        accept(p)
        enterBattle(p)
        clearWaves(p, function()
            chat(p, '!quest remove ' .. questId)
            chat(p, '!quest add ' .. questId)
            p.player:seedCharVar(progName, 10)
        end)
        for _ = 1, winDelayTicks do
            p:tickContentUpdate():drain()
        end

        p:assertHasQuest(questId):assertPublicArea()
        assert(progOf(p) == 10, 'the replacement at the same step must not inherit the old victory')
        assert(p.player:getCharVar('Quest[' .. questId .. ']Milestone:battle:won') == 0)
        assert(heldTransceivers(p) == 0, 'the old victory grants no transceiver')
    end)

    it('regrants a lost transceiver at the Prog 20 report and moves to Prog 30', function()
        local p = start({ prog = 20 })
        assert(heldTransceivers(p) == 0)
        officer(p):expectDelegatedEvent('processEvent_010')
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the report regrants the transceiver once')
        p:advanceEvent():expectSucceeded():expectEnd():assertPhase(questId, 2)
        assert(progOf(p) == 30 and heldTransceivers(p) == 1)

        officer(p):expectDelegatedEvent('processEvent_010_1'):expectNoDelegatedEvent('processEvent_010')
        p:advanceEvent():expectSucceeded()
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held transceiver is not granted again')
        assert(progOf(p) == 30 and heldTransceivers(p) == 1)
    end)

    it('regrants a lost transceiver on Guincum\'s Prog 30 reminder', function()
        local p = start({ prog = 30 })
        officer(p):expectDelegatedEvent('processEvent_010_1')
        p:advanceEvent():expectSucceeded()
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the reminder regrants the transceiver once')
        assert(progOf(p) == 30 and heldTransceivers(p) == 1)
        p:assertQuestEnpc(questId, bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, bahamut.questIcon.NONE)
    end)

    for _, prog in ipairs({ 20, 40 }) do
        it('does not arm or route the glade entry at Prog ' .. prog, function()
            local p = start({ prog = prog })
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, gladeEntryName)
            moveToGlade(p)
            pushGlade(p):expectNoDelegatedEvent(joinAsk)
            p:assertPublicArea()
            assert(progOf(p) == prog)
        end)
    end

    for _, answer in ipairs({ 0, 2 }) do
        it('stays outside the glade instance when the instance ask answers ' .. answer, function()
            local p = start({ prog = 30 })
            moveToGlade(p)
            pushGlade(p):expectSucceeded():expectDelegatedEvent(joinAsk)
            p:advanceEvent(answer):expectSucceeded()
            p:assertZone(bahamut.zone.COERTHAS_EASTERN_LOWLANDS):assertPublicArea()
            assert(progOf(p) == 30)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, gladeEntryName)
        end)
    end

    it('asks Enter this instance? into the glade with only the instance cast inside', function()
        local p = start({ prog = 30 })
        for _, name in ipairs({ 'Gc_1060011', 'Com0l4_Nymiene', 'Com0l4_Aergfloh' }) do
            assert(p.app:scriptActorId(bahamut.zone.COERTHAS_EASTERN_LOWLANDS, name) == 0,
                name .. ' must stand only inside the glade instance')
        end

        enterGlade(p)
        assert(progOf(p) == 30, 'entering must not advance')
        p:assertPhase(questId, 2)
        p:assertQuestEnpc(questId, bahamut.enpcClass.EBRELNAUX, bahamut.questIcon.MAP)
        p:assertQuestEnpc(questId, bahamut.enpcClass.NYMIENE, bahamut.questIcon.NONE)
        p:assertQuestEnpc(questId, bahamut.enpcClass.AERGFLOH, bahamut.questIcon.NONE)
    end)

    -- The harness exposes no player position, so the warp is read off the fixture's section handler.
    local function runGladePush(case)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local push = sectionFor(quest, 30, bahamut.zone.COERTHAS_EASTERN_LOWLANDS, gladeEntryName).onPush
        assert(type(push) == 'function', 'the Prog 30 section must push the glade entry')
        quest.getProg = function() return case.prog or 30 end
        local run = { events = {}, warps = {}, flags = {}, ended = 0 }
        quest.setFlag = function(_, _, name, value)
            run.flags[#run.flags + 1] = name .. '=' .. tostring(value)
        end
        local player =
        {
            isDead = function() return case.dead == true end,
            getPrivateArea = function() return case.privateArea end,
            getPos = function() return case.pos end,
            endEvent = function() run.ended = run.ended + 1 end,
        }
        withGlobals(
            {
                callClientFunction = function(_, _, _, _, name)
                    run.events[#run.events + 1] = name
                    return case.answer or 1
                end,
                getWorldManager = function()
                    return
                    {
                        warpToPrivateArea = function(_, _, name, level, x, y, z, rot)
                            run.warps[#run.warps + 1] = { name = name, level = level, x = x, y = y, z = z, rot = rot }
                        end,
                    }
                end,
            }, push, player, {}, { isValid = function() return true end })
        return run
    end

    it('enters the glade on the spot it was asked from and resets the first talks', function()
        local pos = { [0] = gladePost.x + 3.000, [1] = gladePost.y + 0.500, [2] = gladePost.z - 2.000, [3] = 1.250 }
        local run = runGladePush({ pos = pos })
        assert(#run.events == 1 and run.events[1] == joinAsk, 'the glade asks Enter this instance? once')
        assert(run.ended == 1)
        assert(#run.warps == 1, 'the glade warps once')
        local warp = run.warps[1]
        assert(warp.name == pastArea and warp.level == gladeType)
        assert(warp.x == pos[0] and warp.y == pos[1] and warp.z == pos[2] and warp.rot == pos[3],
            'the instance loads on the same spot')
        assert(table.concat(run.flags, ' ') == 'NymieneTalkDone=false AergflohTalkDone=false',
            'each visit clears both first-talk marks, got ' .. table.concat(run.flags, ' '))

        local declined = runGladePush({ pos = pos, answer = 0 })
        assert(#declined.warps == 0 and #declined.flags == 0, 'a declined ask stays put and keeps the marks')
    end)

    it('ignores a glade push off the post, knocked out, from a private area or outside Prog 30', function()
        local onPost = { [0] = gladePost.x, [1] = gladePost.y, [2] = gladePost.z, [3] = 0 }
        for _, case in ipairs(
            {
                { name = '14 yalms east',  pos = { [0] = gladePost.x + 14.1, [1] = gladePost.y, [2] = gladePost.z, [3] = 0 } },
                { name = '14 yalms north', pos = { [0] = gladePost.x, [1] = gladePost.y, [2] = gladePost.z + 14.1, [3] = 0 } },
                { name = 'knocked out',    pos = onPost,                                                                     dead = true },
                { name = 'private area',   pos = onPost,                                                                     privateArea = { name = pastArea, type = gladeType } },
                { name = 'Prog 20',        pos = onPost,                                                                     prog = 20 },
                { name = 'Prog 40',        pos = onPost,                                                                     prog = 40 },
            }) do
            local run = runGladePush(case)
            assert(#run.events == 0 and #run.warps == 0 and #run.flags == 0, case.name .. ' must not open the glade')
            assert(run.ended == 1, case.name .. ' ends the push event once')
        end
    end)

    it('plays the first Nymiene and Aergfloh talks once per visit, then their repeats', function()
        local p = start({ prog = 30 })
        enterGlade(p)
        for _, visit in ipairs({ 'first visit', 'second visit' }) do
            p:assertNamedFlag(questId, 'NymieneTalkDone', false):assertNamedFlag(questId, 'AergflohTalkDone', false)
            talkInGlade(p, 'Com0l4_Nymiene'):expectDelegatedEvent('processEventNymiene')
                :expectNoDelegatedEvent('processEventNymiene_01')
            local args = delegatedNumbers(p, 'processEventNymiene')
            assert(#args == 1 and args[1] == 0, visit .. ': Nymiene takes 0 without Quid Pro Quo')
            p:advanceEvent():expectSucceeded():expectEnd()
            p:assertNamedFlag(questId, 'NymieneTalkDone', true)
            talkInGlade(p, 'Com0l4_Nymiene'):expectDelegatedEvent('processEventNymiene_01')
                :expectNoDelegatedEvent('processEventNymiene')
            p:advanceEvent():expectSucceeded()

            talkInGlade(p, 'Com0l4_Aergfloh'):expectDelegatedEvent('processEventAergfloh')
                :expectNoDelegatedEvent('processEventAergfloh_01')
            p:advanceEvent():expectSucceeded():expectEnd()
            p:assertNamedFlag(questId, 'AergflohTalkDone', true)
            talkInGlade(p, 'Com0l4_Aergfloh'):expectDelegatedEvent('processEventAergfloh_01')
                :expectNoDelegatedEvent('processEventAergfloh')
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == 30, visit .. ': the glade talks hold Prog 30')
            p:assertPrivateArea(pastArea, gladeType)

            -- Leave through the fence and ask back in for the next visit.
            p:trigger(actorIn(p, bahamut.zone.COERTHAS_EASTERN_LOWLANDS, gladeExitName, pastArea, gladeType), 'exit', 'push')
                :expectSucceeded()
            p:assertZone(bahamut.zone.COERTHAS_EASTERN_LOWLANDS):assertPublicArea():assertPhase(questId, 2)
            assert(progOf(p) == 30, 'leaving the instance must not change Prog')
            p.player:completeZoneIn()
            enterGlade(p)
        end
    end)

    it('passes Nymiene 1 for a player who completed Quid Pro Quo', function()
        local p = start({ prog = 30, completed = { bahamut.quest.side.QUID_PRO_QUO } })
        enterGlade(p)
        talkInGlade(p, 'Com0l4_Nymiene'):expectDelegatedEvent('processEventNymiene')
        local args = delegatedNumbers(p, 'processEventNymiene')
        assert(#args == 1 and args[1] == 1, 'Nymiene takes 1 after Quid Pro Quo')
    end)

    it('delivers the transceiver to Ebrelnaux and loads back out with only the journal line', function()
        local p = start({ prog = 20 })
        officer(p):expectDelegatedEvent('processEvent_010')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 30 and heldTransceivers(p) == 1)
        enterGlade(p)
        talkInGlade(p, 'Gc_1060011'):expectDelegatedEvent('processEvent_015')
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held transceiver is not granted again')
        p:advanceEvent():expectSucceeded()
        assert(messageCount(p, nil, 0x04, JOURNAL_UPDATED) == 1, 'the delivery writes the journal once')
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0,
            'the delivery shows no objectives toast')
        p:assertZone(bahamut.zone.COERTHAS_EASTERN_LOWLANDS):assertPublicArea():assertPhase(questId, 3)
        assert(progOf(p) == 40 and heldTransceivers(p) == 0, 'the delivery removes the transceiver at Prog 40')
        p.player:completeZoneIn()
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, gladeEntryName)
        pushGlade(p):expectNoDelegatedEvent(joinAsk)
        p:assertPublicArea()
    end)

    it('regrants a lost transceiver at Ebrelnaux before the delivery', function()
        local p = start({ prog = 30, zoneId = bahamut.zone.COERTHAS_EASTERN_LOWLANDS, privateArea = pastArea, privateAreaType = gladeType })
        assert(heldTransceivers(p) == 0)
        talkInGlade(p, 'Gc_1060011'):expectDelegatedEvent('processEvent_015')
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'Ebrelnaux regrants the transceiver once')
        p:advanceEvent():expectSucceeded():assertPublicArea():assertPhase(questId, 3)
        assert(progOf(p) == 40 and heldTransceivers(p) == 0)
    end)

    -- Ebrelnaux's talk on the fixture's section handler, logging each grant, client call,
    -- endEvent, transition, removal and warp in order.
    local function runEbrelnaux(held, transitionResult)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local talk = sectionFor(quest, 30, bahamut.zone.COERTHAS_EASTERN_LOWLANDS, 'Gc_1060011').onTrigger
        assert(type(talk) == 'function', 'Ebrelnaux must talk at Prog 30')
        quest.getProg = function() return 30 end
        local log = {}
        quest.transition = function(_, _, spec)
            log[#log + 1] = 'transition:' .. spec.milestone .. ':' .. spec.prog.from .. '>' .. spec.prog.to ..
                ':' .. spec.journal.phase
            return transitionResult
        end
        local pos = { [0] = 1336.500, [1] = 227.415, [2] = 1339.250, [3] = 2.500 }
        local player =
        {
            getPos = function() return pos end,
            getPrivateArea = function() return { name = pastArea, type = gladeType } end,
            endEvent = function() log[#log + 1] = 'endEvent' end,
            sendGameMessage = function() end,
            getItemPackage = function()
                return
                {
                    hasItem = function(_, itemId) return itemId == transceiver and held end,
                    addItem = function(_, itemId)
                        log[#log + 1] = 'add:' .. itemId
                        held = true
                        return bahamut.invError.SUCCESS
                    end,
                    removeItem = function(_, itemId)
                        log[#log + 1] = 'remove:' .. itemId
                        held = false
                    end,
                }
            end,
        }
        withGlobals(
            {
                getWorldMaster = function() return { actorId = 0x5FF80001 } end,
                callClientFunction = function(_, _, _, _, name) log[#log + 1] = name end,
                getWorldManager = function()
                    return
                    {
                        warpToPublicArea = function(_, _, x, y, z, rot)
                            assert(x == pos[0] and y == pos[1] and z == pos[2] and rot == pos[3],
                                'the delivery loads back out on the same spot')
                            log[#log + 1] = 'warp'
                        end,
                    }
                end,
            }, talk, player, {}, { isValid = function() return true end, updateENpcs = function() end })
        return table.concat(log, ' '), held
    end

    it('saves the delivery, then removes the transceiver and loads back out on the same spot', function()
        local order, held = runEbrelnaux(true, 'applied')
        assert(order == 'processEvent_015 endEvent transition:transceiver:delivered:30>40:3 remove:' .. transceiver .. ' warp',
            'talk, end, advance, remove, then warp; got ' .. order)
        assert(held == false)
        order = runEbrelnaux(false, 'applied')
        assert(order == 'add:' .. transceiver .. ' processEvent_015 endEvent transition:transceiver:delivered:30>40:3 remove:' ..
            transceiver .. ' warp', 'a lost transceiver is regranted first; got ' .. order)
    end)

    it('keeps the transceiver and the instance when the delivery is refused', function()
        local order, held = runEbrelnaux(true, 'refused')
        assert(order == 'processEvent_015 endEvent transition:transceiver:delivered:30>40:3',
            'a refused advance neither removes nor warps; got ' .. order)
        assert(held == true)
    end)

    -- Guincum's final talk on the fixture's section handler, logging each removal, client call,
    -- endEvent, transition and graphic in order. A paid milestone skips admission.
    local function runGuincumClear(opts)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local talk = sectionFor(quest, 40, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum').onTrigger
        assert(type(talk) == 'function', 'Guincum must talk at Prog 40')
        local log = {}
        local completed = {}
        for _, id in ipairs(opts.completed or {}) do completed[id] = true end

        local held = opts.stray == true
        quest.getProg = function() return 40 end
        quest.getCharVar = function() return opts.paid and 1 or 0 end
        quest.transition = function(_, _, spec)
            log[#log + 1] = 'transition:' .. spec.milestone
            return opts.transitionResult or 'queued'
        end
        local player =
        {
            hasCompletedQuest = function(_, id) return completed[id] == true end,
            endEvent = function() log[#log + 1] = 'endEvent' end,
            getItemPackage = function()
                return
                {
                    hasItem = function(_, itemId) return itemId == transceiver and held end,
                    removeItem = function(_, itemId)
                        log[#log + 1] = 'remove:' .. itemId
                        held = false
                    end,
                }
            end,
        }
        local npc =
        {
            setQuestGraphic = function(_, _, graphic) log[#log + 1] = 'graphic:' .. graphic end,
        }
        local oldCheck = bahamut.questReward.check
        bahamut.questReward.check = function(_, reward)
            assert(not opts.paid, 'a paid milestone skips admission')
            assert(reward.seal_amount == 500, 'admission checks the 500 Storm Seals')
            return opts.checked == false and bahamut.invError.SUCCESS + 1 or bahamut.invError.SUCCESS
        end
        local ok, err = pcall(withGlobals,
            {
                callClientFunction = function(_, _, _, _, event, ...)
                    log[#log + 1] = table.concat({ event, ... }, ',')
                end,
            }, talk, player, npc, { isValid = function() return true end })
        bahamut.questReward.check = oldCheck
        assert(ok, err)
        return table.concat(log, ' ')
    end

    it('removes a stray transceiver, opens the reward window, then settles and clears the mark', function()
        local order = runGuincumClear({ stray = true })
        assert(order == 'remove:' .. transceiver .. ' processEvent_020,0 sqrwa,1541,1,1,5 endEvent transition:completion:event ' ..
            'graphic:' .. bahamut.questGraphic.NONE, 'remove, talk, reward window, end, settle, then clear; got ' .. order)
    end)

    it('retries a paid completion without another reward window', function()
        local order = runGuincumClear({ paid = true })
        assert(order == 'processEvent_020,0 endEvent transition:completion:event graphic:' .. bahamut.questGraphic.NONE,
            'a paid milestone only retries completion; got ' .. order)
    end)

    it('refuses the final talk before the scene when the seal wallet cannot take the reward', function()
        local order = runGuincumClear({ checked = false })
        assert(order == 'endEvent', 'a refused admission only ends the event; got ' .. order)
    end)

    it('keeps the report mark when the settlement is refused', function()
        local order = runGuincumClear({ transitionResult = 'refused' })
        assert(order == 'processEvent_020,0 sqrwa,1541,1,1,5 endEvent transition:completion:event',
            'a refused settlement keeps the mark; got ' .. order)
    end)

    for _, case in ipairs(
        {
            { name = 'without a sibling fourth quest',  completed = {},                                                                 arg = 0 },
            { name = 'after The Mail Must Get Through', completed = { bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH }, arg = 1 },
            { name = 'after Arms Race',                 completed = { bahamut.quest.grandCompany.immortalFlames.ARMS_RACE },            arg = 1 },
        }) do
        it('passes ' .. case.arg .. ' to the final talk ' .. case.name, function()
            local order = runGuincumClear({ completed = case.completed })
            assert(order:find('processEvent_020,' .. case.arg .. ' ', 1, true) ~= nil, 'got ' .. order)

            local p = start({ prog = 40, completed = case.completed })
            finalTalk(p)
            local args = delegatedNumbers(p, 'processEvent_020')
            assert(#args == 1 and args[1] == case.arg, 'processEvent_020 must carry ' .. case.arg)
        end)
    end

    it('completes the full production offer, waves, glade and turn-in route', function()
        finish(readyToFinish())
    end)

    it('refuses the turn-in at a full seal wallet before the final talk', function()
        local p = readyToFinish()
        chat(p, '!addcurrency ' .. sealItem .. ' 9600')
        officer(p):expectEnd():expectNoDelegatedEvent('processEvent_020'):expectNoDelegatedEvent('sqrwa')
            :assertHasQuest(questId)
            :assertQuestEnpc(questId, bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, bahamut.questIcon.PLATE)
        assert(progOf(p) == 40, 'a refused wallet keeps the turn-in open')
        assert(p.player:getCharVar(milestoneName) == 0, 'a refused wallet must not mark the reward as paid')
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        chat(p, '!delcurrency ' .. sealItem .. ' 200')
        finish(p)
    end)

    it('grants only once on duplicate officer talk', function()
        local p = readyToFinish()
        finish(p)
        officer(p):expectNoDelegatedEvent('processEvent_020'):expectNoDelegatedEvent('sqrwa'):assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 0)
    end)

    it('retries an interrupted final talk without replaying the battle', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!release')
        p:assertHasQuest(questId)
        assert(progOf(p) == 40)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    it('does not settle a run replaced during the final talk', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 40)
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('sqrwa'):assertHasQuest(questId)
        assert(progOf(p) == 40, 'the replacement at the same step must not settle')
        assert(settlementLines(p) == 0, 'a replaced run settles nothing')
    end)

    it('does not settle a run replaced while the reward window is open', function()
        local p = readyToFinish()
        finalTalk(p)
        p:advanceEvent():expectSucceeded()
        expectRewardWindow(p)
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 40)
        p:advanceEvent():expectSucceeded():assertHasQuest(questId)
        assert(progOf(p) == 40)
        assert(settlementLines(p) == 0, 'a replaced run settles nothing')
    end)

    -- The next orders also need the other companies' fourth quests; without them Guincum gives the hint.
    it('opens An Officer and a Wise Man at Guincum once settled', function()
        local p = readyToFinish(
            {
                level = 25,
                completed =
                {
                    bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH,
                    bahamut.quest.grandCompany.immortalFlames.ARMS_RACE,
                },
            })
        -- Settlement refreshes Guincum to NONE, not to the next offer, so his mark waits for his next spawn.
        finish(p, true)
        officer(p):expectDelegatedEvent('processEventGUINCUMStart'):expectNoDelegatedEvent('processEvent_hint')
        p:advanceEvent(1):expectSucceeded():assertNoQuest(questId)
            :assertHasQuest(bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN)
    end)

    it('answers with the An Officer and a Wise Man hint once settled without the recruit quests', function()
        local p = readyToFinish({ level = 25 })
        finish(p, false)
        officer(p):expectDelegatedEvent('processEvent_hint'):expectNoDelegatedEvent('processEventGUINCUMStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
            :assertNoQuest(bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN)
    end)

    describe('content script', function()
        local starterId = 0x100
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001
        local spawnIds = bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA
        local boundaryRadius = 70

        -- One module load per case; the mocks record every send, grant, engage, warp and transition.
        local function load(opts)
            opts = opts or {}
            local rec = { ops = {}, spawns = {} }
            local hp = {}
            local mobs = {}
            local forgotten = {}
            local area

            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local mob = { actorId = mobBase + #rec.spawns - 1, engaged = false }
                mob.changeState = function() end
                mob.isEngaged = function(self) return self.engaged end
                hp[mob.actorId] = 1
                mobs[mob.actorId] = mob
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
                    attentionMessage = function(_, id, param)
                        rec.ops[#rec.ops + 1] = { tag = 'attention', id = id, param = param }
                    end,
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
                                giveKeyItem = function(_, itemId)
                                    rec.ops[#rec.ops + 1] = { tag = 'keyItem', itemId = itemId }
                                    return not opts.grantRefused
                                end,
                            },
                        }, { __index = bahamut }),
                }, { __index = _G })

            local chunk, err = loadfile(contentPath)
            assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()

            local questRun = { valid = true }
            questRun.isValid = function(self) return self.valid end
            questRun.transition = function(_, change)
                rec.ops[#rec.ops + 1] =
                {
                    tag = 'transition',
                    from = change.prog.from,
                    to = change.prog.to,
                    milestone = change.milestone,
                    phase = change.journal and change.journal.phase,
                    cause = change.cause,
                }
                return opts.transitionResult or 'applied'
            end
            questRun.updateENpcs = function() end

            local starter =
            {
                actorId = starterId,
                dead = false,
                prog = 10,
                pos = { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z, [3] = 0.000 },
            }
            starter.isDead = function(self) return self.dead end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getQuest = function() return questRun end
            starter.getCharVar = function(self, name) return name == progName and self.prog or nil end
            starter.getPos = function(self) return self.pos end
            starter.getActorInInstance = function(_, actorId)
                local value = hp[actorId]
                return value ~= nil and not forgotten[actorId] and { getHP = function() return value end } or nil
            end

            local director = { addMember = function() end, startContentGroup = function() end }
            area = { contentAreaId = 1, runId = 1, mobs = {} }
            area.getMobs = function(self) return self.mobs end
            area.getContentDirector = function() return director end
            area.sendGameMessage = function(_, _, id, _, param, count)
                rec.ops[#rec.ops + 1] = { tag = 'msg', id = id, param = param, count = count }
            end
            area.sendGameMessageLocalizedDisplayName = function(_, _, id, _, displayId)
                rec.ops[#rec.ops + 1] = { tag = 'msgLoc', id = id, displayId = displayId }
            end
            area.contentFinished = function()
                rec.ops[#rec.ops + 1] = { tag = 'finished' }
            end

            content.onCreate(starter, area, director)
            starter.privateArea = { name = contentName, type = 1, instance = 1 }

            -- Drops the mob from getMobs with its HP left at 1.
            local function vanish(actorId)
                for index, mob in ipairs(area.mobs) do
                    if mob.actorId == actorId then
                        table.remove(area.mobs, index)
                        break
                    end
                end
            end

            -- Also leaves the actor unresolvable in the instance.
            local function forget(actorId)
                vanish(actorId)
                forgotten[actorId] = true
            end

            local function kill(actorId)
                hp[actorId] = 0
                forgotten[actorId] = nil
                vanish(actorId)
            end

            return
            {
                rec = rec,
                area = area,
                mobs = mobs,
                starter = starter,
                content = content,
                questRun = questRun,
                kill = kill,
                vanish = vanish,
                forget = forget,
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

        local function dutyOps(rec)
            local found = {}
            for _, op in ipairs(rec.ops) do
                if op.tag == 'msg' or op.tag == 'msgLoc' or op.tag == 'attention' then
                    found[#found + 1] = op
                end
            end

            return found
        end

        -- The lines after `seen` match `expected` field for field; returns the new count.
        local function expectLines(rec, seen, expected, step)
            local got = dutyOps(rec)
            assert(#got == seen + #expected,
                step .. ': expected ' .. #expected .. ' new lines, got ' .. (#got - seen))
            for index, want in ipairs(expected) do
                local line = got[seen + index]
                for key, value in pairs(want) do
                    assert(line[key] == value, step .. ' line ' .. index .. ': ' .. key .. ' expected ' ..
                        tostring(value) .. ', got ' .. tostring(line[key]))
                end
            end

            return #got
        end

        -- These runs show no engage or defeated line (bT5iqBUgjuI, BgDBvne06_s).
        local function assertNoMobLines(rec, step)
            for _, op in ipairs(rec.ops) do
                assert(op.tag ~= 'msgLoc' and op.id ~= bahamut.gameMessage.MOB_GROUP_ENGAGED and
                    op.id ~= bahamut.gameMessage.MOB_ENGAGED and op.id ~= bahamut.gameMessage.MOB_GROUP_DEFEATED and
                    op.id ~= bahamut.gameMessage.MOB_DEFEATED, step .. ' sends text ' .. tostring(op.id))
            end
        end

        local function unboundCount(rec)
            local count = 0
            for _, op in ipairs(opsTagged(rec, 'msg')) do
                if op.id == bahamut.gameMessage.UNBOUND_FROM_DUTY then
                    count = count + 1
                end
            end

            return count
        end

        -- Op tags from index `first` on, without engage ops.
        local function tagsFrom(rec, first)
            local tags = {}
            for index = first, #rec.ops do
                local op = rec.ops[index]
                if op.tag ~= 'engage' then
                    tags[#tags + 1] = op.tag == 'msg' and op.id == bahamut.gameMessage.UNBOUND_FROM_DUTY and 'unbound' or op.tag
                end
            end

            return table.concat(tags, ',')
        end

        -- Leaves the veles alive with elapsed at 5 s.
        local function clearTwoWaves(w)
            w.tick()
            w.kill(mobBase)
            w.kill(mobBase + 1)
            w.tick(2)
            w.kill(mobBase + 2)
            w.kill(mobBase + 3)
            w.tick(2)
        end

        -- The tick after the veles falls starts the hold, so the win runs winDelayTicks ticks later.
        local function startHold(w)
            clearTwoWaves(w)
            w.kill(mobBase + 4)
            w.tick()
            assert(#opsTagged(w.rec, 'transition') == 0 and #opsTagged(w.rec, 'finished') == 0, 'the last kill starts the hold')
        end

        local function assertWonAt(rec, pos, step)
            local transitions = opsTagged(rec, 'transition')
            assert(#transitions == 1 and transitions[1].from == 10 and transitions[1].to == 20 and
                transitions[1].milestone == 'battle:won' and transitions[1].phase == 1 and transitions[1].cause == 'immediate',
                step .. ' moves the run to Prog 20 once')
            local ejects = opsTagged(rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == pos[0] and ejects[1].y == pos[1] and ejects[1].z == pos[2] and
                ejects[1].rot == pos[3], step .. ' leaves the private copy on the current spot')
            assert(#opsTagged(rec, 'finished') == 1 and unboundCount(rec) == 1, step .. ' unbinds once')
        end

        local function assertFailEject(rec, step)
            local ejects = opsTagged(rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == failEject.x and ejects[1].y == failEject.y and
                ejects[1].z == failEject.z and ejects[1].rot == failEject.rot, step .. ' ejects past the entry circle once')
            assert(#opsTagged(rec, 'finished') == 1 and unboundCount(rec) == 1, step .. ' unbinds once')
            assert(#opsTagged(rec, 'transition') == 0 and #opsTagged(rec, 'keyItem') == 0, step .. ' earns nothing')
        end

        it('prints the objective, bind and 8 s timer lines and names the veles across the waves', function()
            local w = load()
            assert(#w.rec.spawns == 2 and w.rec.spawns[1] == spawnIds.IMPERIAL_FUNDITOR_1 and
                w.rec.spawns[2] == spawnIds.IMPERIAL_BESTIARIUS_1)

            w.tick()
            local seen = expectLines(w.rec, 0,
                {
                    { tag = 'msg', id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = bestiarius, count = 2 },
                    { tag = 'msg', id = bahamut.gameMessage.BOUND_BY_DUTY },
                }, 'entry')
            w.tick(7)
            seen = expectLines(w.rec, seen, {}, 'the timer line waits 8 s')
            w.tick()
            seen = expectLines(w.rec, seen,
                { { tag = 'msg', id = bahamut.gameMessage.TIME_REMAINING, param = 30 } }, 'timer')
            w.tick()
            seen = expectLines(w.rec, seen, {}, 'wave 1 holds')

            w.kill(mobBase)
            w.kill(mobBase + 1)
            w.tick()
            seen = expectLines(w.rec, seen,
                { { tag = 'msg', id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = triarius, count = 2 } }, 'wave 1 cleared')
            assert(#w.rec.spawns == 4 and w.rec.spawns[3] == spawnIds.IMPERIAL_TRIARIUS_1 and
                w.rec.spawns[4] == spawnIds.IMPERIAL_SPECULATOR_1)
            w.tick()
            seen = expectLines(w.rec, seen, {}, 'wave 2 waits quietly')

            w.kill(mobBase + 2)
            w.kill(mobBase + 3)
            w.tick()
            seen = expectLines(w.rec, seen,
                { { tag = 'msg', id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = veles, count = 1 } }, 'wave 2 cleared')
            assert(#w.rec.spawns == 5 and w.rec.spawns[5] == spawnIds.IMPERIAL_VELES_1)
            w.tick()
            seen = expectLines(w.rec, seen, {}, 'the veles waits quietly')
            assert(#opsTagged(w.rec, 'engage') == 0, 'no wave is engaged before it is attacked')

            w.kill(mobBase + 4)
            w.tick(winDelayTicks)
            seen = expectLines(w.rec, seen, {}, 'the win hold')
            w.tick()
            expectLines(w.rec, seen,
                {
                    { tag = 'msg',       id = bahamut.gameMessage.UNBOUND_FROM_DUTY },
                    { tag = 'attention', id = bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, param = questId },
                }, 'win')
            w.tick(3)
            assert(#opsTagged(w.rec, 'finished') == 1 and unboundCount(w.rec) == 1, 'a finished run stays quiet')
            assertNoMobLines(w.rec, 'the run')
        end)

        for _, how in ipairs({ 'vanish', 'forget' }) do
            it('does not count a wave member that leaves the mob list alive (' .. how .. ') as a kill', function()
                local w = load()
                w.tick()
                local seen = #dutyOps(w.rec)
                w[how](mobBase)
                w[how](mobBase + 1)
                w.tick(4)
                expectLines(w.rec, seen, {}, 'a removed wave')
                assert(#w.rec.spawns == 2 and #opsTagged(w.rec, 'transition') == 0 and
                    #opsTagged(w.rec, 'finished') == 0, 'a removal neither advances nor ends the duty')

                w.kill(mobBase)
                w.kill(mobBase + 1)
                w.tick()
                expectLines(w.rec, seen,
                    { { tag = 'msg', id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = triarius, count = 2 } },
                    'the real kills')
                assert(#w.rec.spawns == 4, 'the real kills spawn wave 2')
            end)
        end

        it('pulls idle wave partners onto the starter once a member is engaged, with no engage line', function()
            local w = load()
            w.tick(4)
            assert(#opsTagged(w.rec, 'engage') == 0, 'an unattacked wave stands idle')
            w.mobs[mobBase].engaged = true
            w.tick()
            local engages = opsTagged(w.rec, 'engage')
            assert(#engages == 1 and engages[1].actor == mobBase + 1 and engages[1].target == starterId,
                'the idle bestiarius joins its engaged partner')
            w.tick(2)
            assert(#opsTagged(w.rec, 'engage') == 1, 'a partner is pulled once')
            w.mobs[mobBase + 1].engaged = true
            w.tick(3)
            assertNoMobLines(w.rec, 'an engaged live wave')

            w.kill(mobBase)
            w.kill(mobBase + 1)
            w.tick(2)
            assert(#opsTagged(w.rec, 'engage') == 1, 'wave 2 stands idle until attacked')
            w.mobs[mobBase + 3].engaged = true
            w.tick()
            engages = opsTagged(w.rec, 'engage')
            assert(#engages == 2 and engages[2].actor == mobBase + 2 and engages[2].target == starterId,
                'the idle triarius joins the engaged speculator')

            w.kill(mobBase + 2)
            w.kill(mobBase + 3)
            w.tick()
            w.mobs[mobBase + 4].engaged = true
            w.tick(2)
            assert(#opsTagged(w.rec, 'engage') == 2, 'the lone veles has no partner to pull')
        end)

        it('holds the win 6 s, then unbinds, journals, grants, toasts, finishes and leaves on the spot', function()
            local w = load()
            startHold(w)
            w.tick(winDelayTicks - 1)
            assert(#opsTagged(w.rec, 'transition') == 0 and #opsTagged(w.rec, 'finished') == 0,
                'the win waits ' .. winDelayTicks .. ' s after the kill')
            w.starter.pos = { [0] = fieldPost.x - 31.000, [1] = 57.084, [2] = fieldPost.z - 44.000, [3] = 0.632 }
            local winFrom = #w.rec.ops + 1
            w.tick()
            assert(tagsFrom(w.rec, winFrom) == 'unbound,transition,keyItem,attention,finished,eject',
                'the win runs unbind, journal, transceiver, toast, then the return: got ' .. tagsFrom(w.rec, winFrom))
            local grants = opsTagged(w.rec, 'keyItem')
            assert(#grants == 1 and grants[1].itemId == transceiver, 'the win grants the transceiver once')
            assertWonAt(w.rec, w.starter.pos, 'the win')
            w.tick(3)
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'transition') == 1, 'a won run stays quiet')
        end)

        it('ignores a knockout and the boundary during the win hold', function()
            local ko = load()
            startHold(ko)
            ko.starter.dead = true
            ko.tick(winDelayTicks - 1)
            assert(#opsTagged(ko.rec, 'finished') == 0, 'a knockout in the hold does not release the duty')
            ko.tick()
            assertWonAt(ko.rec, ko.starter.pos, 'a knockout in the hold')

            local strayed = load()
            startHold(strayed)
            strayed.starter.pos = { [0] = fieldPost.x + boundaryRadius + 30, [1] = fieldPost.y, [2] = fieldPost.z, [3] = 1.500 }
            strayed.tick(winDelayTicks - 1)
            assert(#opsTagged(strayed.rec, 'finished') == 0, 'leaving the boundary in the hold does not fail the duty')
            strayed.tick()
            assertWonAt(strayed.rec, strayed.starter.pos, 'a stray past the boundary in the hold')
        end)

        it('ignores the time limit during the win hold', function()
            local w = load()
            clearTwoWaves(w)
            -- Elapsed 1797 s, so the 1800 s limit falls inside the hold.
            w.tick(1792)
            w.kill(mobBase + 4)
            w.tick()
            w.tick(winDelayTicks - 1)
            assert(#opsTagged(w.rec, 'finished') == 0 and #opsTagged(w.rec, 'eject') == 0,
                'the time limit does not fail a won fight')
            w.tick()
            assertWonAt(w.rec, w.starter.pos, 'a win past the limit')
        end)

        it('ejects without the win when the run is replaced during the hold', function()
            local w = load()
            startHold(w)
            w.questRun.valid = false
            w.tick()
            assertFailEject(w.rec, 'a replaced run')
            w.tick(winDelayTicks)
            assert(#opsTagged(w.rec, 'transition') == 0 and #opsTagged(w.rec, 'finished') == 1)
        end)

        it('ejects without the win when the starter leaves Prog 10 mid-wave or during the hold', function()
            local mid = load()
            mid.tick(3)
            mid.starter.prog = 20
            mid.tick()
            assertFailEject(mid.rec, 'Prog 20 mid-wave')
            assert(#opsTagged(mid.rec, 'attention') == 0, 'Prog 20 mid-wave does not toast')

            local held = load()
            startHold(held)
            held.starter.prog = 20
            held.tick()
            assertFailEject(held.rec, 'Prog 20 in the hold')
            held.tick(winDelayTicks)
            assert(#opsTagged(held.rec, 'attention') == 0 and #opsTagged(held.rec, 'finished') == 1,
                'Prog 20 in the hold does not toast')
        end)

        it('keeps the won fight on an abort during the hold', function()
            local w = load()
            startHold(w)
            w.content.onAbort(w.starter, w.area)
            w.content.onAbort(w.starter, w.area)
            assert(#opsTagged(w.rec, 'keyItem') == 1)
            assertWonAt(w.rec, w.starter.pos, 'an abort in the hold')
        end)

        -- Guincum re-grants the transceiver at Prog 20, so a refused grant must not cost the fight.
        it('advances the win when the transceiver grant is refused', function()
            local w = load({ grantRefused = true })
            startHold(w)
            w.tick(winDelayTicks)
            assert(#opsTagged(w.rec, 'keyItem') == 1)
            assertWonAt(w.rec, w.starter.pos, 'a refused grant')
        end)

        for _, case in ipairs({ { result = 'alreadyApplied', grants = 1 }, { result = 'refused', grants = 0 } }) do
            it('grants the transceiver ' .. case.grants .. ' time(s) when the win transition is ' .. case.result, function()
                local w = load({ transitionResult = case.result })
                startHold(w)
                w.tick(winDelayTicks)
                assert(#opsTagged(w.rec, 'keyItem') == case.grants, 'got ' .. #opsTagged(w.rec, 'keyItem') .. ' grants')
                assert(#opsTagged(w.rec, 'attention') == 1 and #opsTagged(w.rec, 'eject') == 1,
                    'the win still toasts and leaves the private copy')
            end)
        end

        it('reminds at 20, 10 and 5 minutes remaining once each', function()
            local w = load()
            local function remindersAt(minutes)
                local found = 0
                for _, op in ipairs(opsTagged(w.rec, 'msg')) do
                    if op.id == bahamut.gameMessage.TIME_REMAINING and op.param == minutes then
                        found = found + 1
                    end
                end

                return found
            end

            w.tick(599)
            assert(remindersAt(30) == 1 and remindersAt(20) == 0, 'no reminder before 10 minutes elapse')
            w.tick()
            assert(remindersAt(20) == 1, 'the 20 minute reminder fires at 600 s')
            w.tick(599)
            assert(remindersAt(20) == 1 and remindersAt(10) == 0, 'no 10 minute reminder before 20 minutes elapse')
            w.tick()
            assert(remindersAt(10) == 1, 'the 10 minute reminder fires at 1200 s')
            w.tick(299)
            assert(remindersAt(10) == 1 and remindersAt(5) == 0, 'no 5 minute reminder before 25 minutes elapse')
            w.tick()
            assert(remindersAt(5) == 1, 'the 5 minute reminder fires at 1500 s')
            w.tick(299)
            assert(remindersAt(20) == 1 and remindersAt(10) == 1 and remindersAt(5) == 1, 'each reminder fires once')
            assert(#opsTagged(w.rec, 'finished') == 0, 'the reminders run out before the limit')
        end)

        it('ejects past the push circle on timeout, abort, the boundary and a replaced run, and leaves a knockout in place', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#opsTagged(w.rec, 'finished') == 0)
            w.tick()
            assertFailEject(w.rec, 'the timeout')

            local aborted = load()
            aborted.tick()
            aborted.content.onAbort(aborted.starter, aborted.area)
            aborted.content.onAbort(aborted.starter, aborted.area)
            assertFailEject(aborted.rec, 'an abort')

            local inside = load()
            inside.tick()
            inside.starter.pos = { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z + boundaryRadius - 0.1, [3] = 0 }
            inside.tick(3)
            assert(#opsTagged(inside.rec, 'finished') == 0, 'the duty holds inside the boundary')
            inside.starter.pos = { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z + boundaryRadius + 0.1, [3] = 0 }
            inside.tick()
            assertFailEject(inside.rec, 'leaving the boundary')

            local replaced = load()
            clearTwoWaves(replaced)
            replaced.questRun.valid = false
            replaced.tick()
            assertFailEject(replaced.rec, 'a replaced run')

            local ko = load()
            ko.tick(2)
            ko.starter.dead = true
            ko.tick(3)
            assert(#opsTagged(ko.rec, 'eject') == 0 and #opsTagged(ko.rec, 'finished') == 1 and
                unboundCount(ko.rec) == 1, 'a knockout releases the duty in place')
        end)
    end)
end)


describe('An Officer and a Wise Man walkthrough', function()
    local questId = bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN
    local prerequisite = bahamut.quest.grandCompany.maelstrom.ENGINEERING_VICTORY
    local mail = bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH
    local armsRace = bahamut.quest.grandCompany.immortalFlames.ARMS_RACE
    local questPath = 'scripts/quests/grand_company/maelstrom/05_An_Officer_and_a_Wise_Man.lua'
    local contentPath = 'scripts/instances/quests/Eastern_La_Noscea/An_Officer_and_a_Wise_Man.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0l501'
    local contentName = 'SimpleContentCom0l501'
    local progName = 'Quest[' .. questId .. ']Prog'
    local milestoneName = 'Quest[' .. questId .. ']Milestone:completion:event'
    local entryName = 'Com0l5_Battle_Entry'
    local fenceName = 'Com0l5_Clearing_Privarea_Exit'
    local yshtolaName = 'Com0l5_Yshtola_Bridge'
    local pastArea = 'PrivateAreaMasterPast'
    local clearingType = 1
    local bridgeType = 1
    local dutyAsk = 'contentsJoinAskInBasaClass'
    local joinAsk = 'instanceAreaJoinAskInBasaClass'
    local startEvent = 'processEventGUINCUMStart'
    local fieldPost = { x = 669.000, y = 49.584, z = -606.000 }
    local failEject = { x = 681.000, y = 49.570, z = -606.000, rot = -1.571 }
    local clearingLanding = { x = 635.000, y = 51.262, z = -607.000, rot = -0.983 }
    local clearingReturn = { x = 656.000, y = 50.466, z = -606.000, rot = 1.571 }
    local bridgeLanding = { x = -320.000, y = 0.000, z = -320.000, rot = 3.142 }
    local mizzenmastLanding = { x = -442.830, y = 21.000, z = 177.820, rot = 2.792 }
    local zanthaelPost = { x = -441.800, y = 21.000, z = 175.000 }
    local journalByProg = { [0] = 0, [10] = 0, [20] = 1, [30] = 2, [40] = 3, [45] = 3 }
    local merlwyb = { name = 'Com0l5_Merlwyb', class = bahamut.enpcClass.MERLWYB, event = 'processEvent_005_merlwyb', flag = 'MerlwybTalkDone' }
    local urianger = { name = 'Com0l5_Urianger', class = bahamut.enpcClass.URIANGER_1060009, event = 'processEvent_005_uri', flag = 'UriangerTalkDone' }
    local bystanders =
    {
        { name = 'Com0l5_Tattooed_Pirate',   event = 'processEvent_015_01' },
        { name = 'Com0l5_Hot_Headed_Pirate', event = 'processEvent_015_02' },
        { name = 'Com0l5_Slaiboli',          event = 'processEvent_015_03' },
        { name = 'Com0l5_Syhrdaeg',          event = 'processEvent_015_04' },
    }
    local sealItem = 1000201
    local OBTAIN_ITEM = 25246
    -- The engine projects every journal write as this line.
    local JOURNAL_UPDATED = 25116
    local ENTERED_INSTANCE = bahamut.gameMessage.M34_HAVE_ENTERED_INSTANCE
    -- The win waits 7 content ticks after the tick that sees the last raider defeated.
    local winDelayTicks = 7
    -- Production raider members 110..113 in the first instance slot.
    local raiderBase = 1073741824 + bahamut.zone.EASTERN_LA_NOSCEA * 524288 + 0x40000 + 110
    local raiderCount = 4

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- opts: withoutPrerequisite, recruitless, missing, level, mainSkill, prog, zoneId, x, y, z,
    -- privateArea, privateAreaType, completed. The Mail and Arms Race seeds gate the orders over the hint.
    local function start(opts)
        opts = opts or {}
        local completed =
        {
            bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY,
            bahamut.quest.grandCompany.maelstrom.TESTING_THE_WATERS,
            bahamut.quest.grandCompany.maelstrom.SEALS_FOR_THE_WHORL,
        }
        if not opts.withoutPrerequisite then completed[#completed + 1] = prerequisite end

        for _, id in ipairs({ mail, armsRace }) do
            if not opts.recruitless and id ~= opts.missing then completed[#completed + 1] = id end
        end

        for _, id in ipairs(opts.completed or {}) do completed[#completed + 1] = id end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = opts.zoneId or bahamut.zone.MAELSTROM_COMMAND,
                x = opts.x,
                y = opts.y,
                z = opts.z,
                privateArea = opts.privateArea,
                privateAreaType = opts.privateAreaType,
                mainSkill = opts.mainSkill or 3,
                level = opts.level or 25,
                completed = completed,
                quests = opts.prog ~= nil and { { id = questId, phase = journalByProg[opts.prog] } } or nil,
                gmLevel = 3,
            })
        chat(p, '!setgc 1 127')
        chat(p, '!setgc 0 0')
        if opts.prog ~= nil then
            p.player:seedCharVar(progName, opts.prog)
        end

        return p
    end

    local function startInClearing(prog)
        return start({ prog = prog, zoneId = bahamut.zone.EASTERN_LA_NOSCEA, privateArea = pastArea, privateAreaType = clearingType })
    end

    local function startOnBridge(opts)
        opts = opts or {}
        opts.zoneId = bahamut.zone.SAILORS_WARD
        opts.privateArea = pastArea
        opts.privateAreaType = bridgeType
        return start(opts)
    end

    local function startAtZanthael(prog)
        return start({ prog = prog, zoneId = bahamut.zone.LIMSA_LOMINSA, x = zanthaelPost.x, y = zanthaelPost.y, z = zanthaelPost.z })
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
    end

    local function moveTo(p, zone, x, y, z)
        assert(p.player:gotoZone(zone, x or 0.000, y or 0.000, z or 0.000))
        p.player:completeZoneIn()
    end

    local function actorIn(p, zone, name, privateAreaName, privateAreaType)
        local actorId = p.app:scriptActorId(zone, name, privateAreaName, privateAreaType)
        assert(actorId ~= 0, name .. ' must have a production spawn')
        return actorId
    end

    local function talkTo(p, zone, name, privateAreaName, privateAreaType)
        return p:trigger(actorIn(p, zone, name, privateAreaName, privateAreaType), 'talkDefault', 'talk'):expectSucceeded()
    end

    local function talkInClearing(p, name)
        return talkTo(p, bahamut.zone.EASTERN_LA_NOSCEA, name, pastArea, clearingType)
    end

    local function talkOnBridge(p, name)
        return talkTo(p, bahamut.zone.SAILORS_WARD, name, pastArea, bridgeType)
    end

    local function officer(p)
        return talkTo(p, bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum')
    end

    local function zanthael(p)
        return talkTo(p, bahamut.zone.LIMSA_LOMINSA, 'Zanthael')
    end

    local function accept(p)
        officer(p):expectDelegatedEvent(startEvent):expectNoDelegatedEvent('processEvent_hint')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(progOf(p) == 10)
    end

    local function pushEntry(p)
        moveTo(p, bahamut.zone.EASTERN_LA_NOSCEA, fieldPost.x, fieldPost.y, fieldPost.z)
        return p:trigger(actorIn(p, bahamut.zone.EASTERN_LA_NOSCEA, entryName), 'pushDefault', 'push')
    end

    local function enterBattle(p)
        pushEntry(p):expectSucceeded():expectDelegatedEvent(dutyAsk)
        p:advanceEvent(1):expectSucceeded():assertPrivateArea(contentName, 1)
        local director = p:findDirector(directorPath)
        assert(director ~= 0, 'entry must create the retail director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
        p.player:completeZoneIn()
    end

    -- The tick after the last kill starts the win hold.
    local function defeatRaiders(p, beforeLastRaider)
        p:tickContentUpdate():drain()
        assert(p.app:mobPosition(raiderBase + raiderCount) == nil, 'the duty spawns exactly four raiders')
        for index = 0, raiderCount - 1 do
            if index == raiderCount - 1 and beforeLastRaider then beforeLastRaider() end

            assert(p.app:mobPosition(raiderBase + index) ~= nil, 'the duty must spawn its real raiders')
            p:damageMob(raiderBase + index, 999999)
            assert(p.app:mobAIState(raiderBase + index) == 'Dead')
        end

        p:tickContentUpdate():drain()
    end

    local function holdWin(p)
        for _ = 1, winDelayTicks - 1 do
            p:tickContentUpdate():drain()
            p:assertPrivateArea(contentName, 1)
            assert(progOf(p) == 10, 'the win waits out its hold after the last kill')
        end

        p:tickContentUpdate():drain()
    end

    local function winBattle(p)
        enterBattle(p)
        defeatRaiders(p)
        holdWin(p)
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPrivateArea(pastArea, clearingType):assertPhase(questId, 1)
        assert(progOf(p) == 20, 'only the four defeated raiders earn the clearing')
        p.player:completeZoneIn()
    end

    -- A warp streams a zone-in; a notice director's spawn sends none.
    local function expectWarped(p)
        local sends = p.last and p.last.zoneInClientSends
        assert(sends ~= nil and #sends > 0, 'the step must warp')
        return p
    end

    local function expectNotWarped(p)
        local sends = p.last and p.last.zoneInClientSends
        assert(sends == nil or #sends == 0, 'the step must not warp')
        return p
    end

    local function messageCount(p, opcode, offset, textId, field)
        local count = 0
        local sends = p.last and p.last[field or 'clientSends'] or {}
        for index = 1, #sends do
            local packet = sends[index]
            if (opcode == nil and packet.opcode >= 0x0166 and packet.opcode <= 0x0168 or packet.opcode == opcode) and
                packet.payload[offset + 1] + packet.payload[offset + 2] * 256 == textId then
                count = count + 1
            end
        end

        return count
    end

    -- The engine's native instance line rides the zone-in burst, a script's the client sends.
    local function instanceLines(p)
        return messageCount(p, nil, 0x04, ENTERED_INSTANCE) + messageCount(p, nil, 0x04, ENTERED_INSTANCE, 'zoneInClientSends')
    end

    local function settlementLines(p)
        return messageCount(p, 0x0139, 0x2E, 33935) + messageCount(p, nil, 0x04, 25086) +
            messageCount(p, nil, 0x04, OBTAIN_ITEM)
    end

    -- The numeric arguments after a delegated event name on its 0x0130 packet, up to the 0x0F terminator.
    local function delegatedNumbers(p, name)
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local payload = sends[index].payload
            if sends[index].opcode == 0x0130 then
                for at = 1, #payload - #name - 1 do
                    local matched = payload[at] == 0x02 and payload[at + #name + 1] == 0
                    for offset = 1, #name do
                        matched = matched and payload[at + offset] == string.byte(name, offset)
                    end

                    if matched then
                        local values = {}
                        local cursor = at + #name + 2
                        while payload[cursor] ~= nil and payload[cursor] ~= 0x0F do
                            local tag = payload[cursor]
                            if tag == 0x00 or tag == 0x01 then
                                values[#values + 1] = ((payload[cursor + 1] * 0x100 + payload[cursor + 2]) * 0x100 +
                                    payload[cursor + 3]) * 0x100 + payload[cursor + 4]
                                cursor = cursor + 5
                            elseif tag == 0x0C then
                                values[#values + 1] = payload[cursor + 1]
                                cursor = cursor + 2
                            elseif tag == 0x1B then
                                values[#values + 1] = payload[cursor + 1] * 0x100 + payload[cursor + 2]
                                cursor = cursor + 3
                            else
                                error(name .. ' must carry only numeric arguments, got tag ' .. tostring(tag))
                            end
                        end

                        return values
                    end
                end
            end
        end

        error(name .. ' was not delegated')
    end

    -- World master lines ride 0x0166-0x0168 with the text id at payload 0x04; display-id
    -- sender lines ride 0x0161-0x0165 with the display id at 0x00 and the text id at 0x08.
    local function dutyLines(p)
        local lines = {}
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            local payload = packet.payload
            if packet.opcode >= 0x0161 and packet.opcode <= 0x0165 then
                lines[#lines + 1] =
                {
                    textId = payload[0x09] + payload[0x0A] * 0x100,
                    displayId = payload[1] + payload[2] * 0x100 + payload[3] * 0x10000 + payload[4] * 0x1000000,
                }
            elseif packet.opcode >= 0x0166 and packet.opcode <= 0x0168 then
                lines[#lines + 1] = { textId = payload[5] + payload[6] * 0x100 }
            end
        end

        return lines
    end

    local function lineCount(lines, textId)
        local count = 0
        for _, line in ipairs(lines) do
            if line.textId == textId then
                count = count + 1
            end
        end

        return count
    end

    -- Each expected text id is sent exactly once, in the listed order.
    local function expectDutyLines(p, expected, step)
        local lines = dutyLines(p)
        local at = 0
        for _, want in ipairs(expected) do
            local count = lineCount(lines, want)
            assert(count == 1, step .. ': text ' .. want .. ' must be sent once, got ' .. count)
            local found
            for index = at + 1, #lines do
                if lines[index].textId == want then
                    found = index
                    break
                end
            end

            assert(found, step .. ': text ' .. want .. ' must follow the previous line')
            at = found
        end

        return lines
    end

    -- Both clearing talks, then the load back to the tunnel.
    local function reportInClearing(p, first, second)
        p:assertQuestEnpc(questId, first.class, bahamut.questIcon.MAP, first.name)
        p:assertQuestEnpc(questId, second.class, bahamut.questIcon.MAP, second.name)
        talkInClearing(p, first.name):expectDelegatedEvent(first.event):expectNoDelegatedEvent(first.event .. '_01')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(messageCount(p, nil, 0x04, JOURNAL_UPDATED) == 0, 'the first talk writes no journal line')
        p:assertPrivateArea(pastArea, clearingType):assertNamedFlag(questId, first.flag, true)
        assert(progOf(p) == 20)
        p:assertQuestEnpc(questId, first.class, bahamut.questIcon.NONE, first.name)
        p:assertQuestEnpc(questId, second.class, bahamut.questIcon.MAP, second.name)

        talkInClearing(p, second.name):expectDelegatedEvent(second.event):expectNoDelegatedEvent(second.event .. '_01')
        expectWarped(p:advanceEvent():expectSucceeded():expectEnd())
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea():assertPhase(questId, 2)
        assert(progOf(p) == 30, 'the second distinct talk moves the Prog to 30')
        p.player:completeZoneIn()
    end

    local function findDirectorOrFail(p)
        local director = p:findDirector('AfterQuestWarpDirector')
        assert(director ~= 0, 'the warp must stage its retail notice director')
        return director
    end

    -- Rides the lift and lands on the Bridge, where the engine alone prints the instance line.
    local function rideToBridge(p, scene)
        zanthael(p):expectDelegatedEvent(scene)
        expectWarped(p:advanceEvent(1):expectSucceeded():expectEnd())
        local warpLines = instanceLines(p)
        p:assertZone(bahamut.zone.SAILORS_WARD):assertPrivateArea(pastArea, bridgeType)
        p.player:completeZoneIn()
        p:trigger(findDirectorOrFail(p), 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd():expectNoDelegatedEvent('sqrwa')
        assert(warpLines == 1 and instanceLines(p) == 0, 'the arrival prints one native instance line and none by hand')
        assert(settlementLines(p) == 0, 'the Bridge arrival pays nothing')
    end

    local function readyToFinish()
        local p = start()
        accept(p)
        winBattle(p)
        reportInClearing(p, merlwyb, urianger)
        moveTo(p, bahamut.zone.LIMSA_LOMINSA, zanthaelPost.x, zanthaelPost.y, zanthaelPost.z)
        rideToBridge(p, 'processEvent_elevator_nq1')
        assert(progOf(p) == 40)
        p:assertPhase(questId, 3)
        return p
    end

    local function finalTalk(p)
        return talkOnBridge(p, yshtolaName):expectDelegatedEvent('processEvent_015')
    end

    -- The talk closes and the exit warps at once; the hidden Prog 45 records with it.
    local function hearYshtola(p)
        finalTalk(p)
        expectWarped(p:advanceEvent():expectSucceeded():expectEnd())
        assert(messageCount(p, nil, 0x04, JOURNAL_UPDATED) == 0, 'the hidden step writes no journal line')
        assert(settlementLines(p) == 0, 'the Bridge never pays')
        assert(progOf(p) == 45, 'the exit records the hidden Prog 45')
        p:assertPhase(questId, 3):assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
        p.player:completeZoneIn()
    end

    local function openLandingNotice(p)
        p:trigger(findDirectorOrFail(p), 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        return p:advanceEvent():expectSucceeded()
    end

    -- sqrwa carries the EXP, 1, then the calibrated reward slot selectors 1 and 5.
    local function expectRewardWindow(p)
        p:expectDelegatedEvent('sqrwa'):assertHasQuest(questId)
        local args = delegatedNumbers(p, 'sqrwa')
        assert(table.concat(args, ',') == '1891,1,1,5', 'sqrwa must carry 1891,1,1,5, got ' .. table.concat(args, ','))
        assert(settlementLines(p) == 0, 'the reward window opens before settlement')
        assert(progOf(p) == 45)
    end

    local function settleOnLanding(p)
        openLandingNotice(p)
        expectRewardWindow(p)
        p:advanceEvent():expectSucceeded():expectEnd():expectNoDelegatedEvent('sqrwa'):assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'settlement must grant EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'settlement must complete once')
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 1, 'settlement must award the Storm Seals once')
        p:assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
        p:assertNamedFlag(questId, 'ExitWarped', false)
    end

    local function finish(p)
        hearYshtola(p)
        settleOnLanding(p)
    end

    local function sectionFor(quest, prog, zone, name)
        for _, section in ipairs(quest.sections) do
            if section.check(nil, prog) and section[zone] and section[zone][name] then
                return section[zone][name]
            end
        end
    end

    local function findRow(phase, name)
        for _, row in ipairs(phase.enpcs) do
            if type(row) == 'table' and (row.uniqueId == name or row.enpc == name) then
                return row
            end
        end
    end

    local function hasBareRow(phase, class)
        for _, row in ipairs(phase.enpcs) do
            if row == class then return true end
        end

        return false
    end

    -- Runs one fixture handler with the listed globals swapped in, restoring them after.
    local function withGlobals(globals, fn, ...)
        local saved = {}
        for name, value in pairs(globals) do
            saved[name] = _G[name]
            _G[name] = value
        end

        local ok, err = pcall(fn, ...)
        for name in pairs(globals) do
            _G[name] = saved[name]
        end

        assert(ok, err)
    end

    -- Swaps bahamut.questReward.check for one fixture run.
    local function withCheck(check, fn)
        local oldCheck = bahamut.questReward.check
        bahamut.questReward.check = check
        local ok, err = pcall(fn)
        bahamut.questReward.check = oldCheck
        assert(ok, err)
    end

    it('declares native EXP, 300 Storm Seals, a party field battle and its retail rows', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1891)
        assert(reward.seal_company == bahamut.grandCompany.MAELSTROM and reward.seal_amount == 300)
        assert(reward.consume == nil and reward.items == nil, 'the reward carries no item and consumes nothing')
        local field = quest.contentAreas.field
        assert(field.maxPartySize == 3 and field.actor == 'Com0l501' and field.content == contentName)
        assert(field.contentZoneId == bahamut.zone.EASTERN_LA_NOSCEA)
        assert(bahamut.instance.lookup[contentName] == 'Eastern_La_Noscea/An_Officer_and_a_Wise_Man')
        assert(quest.afterWarpDirector == 'AfterQuestWarpDirector')

        local offer = quest.offers[1]
        assert(offer.priority == bahamut.questPriority.OFFER)
        assert(offer[bahamut.zone.MAELSTROM_COMMAND].Storm_Guincum.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        local hint = quest.offers[2]
        assert(hint.priority == bahamut.questPriority.FALLBACK and type(hint.check) == 'function')
        assert(type(hint[bahamut.zone.MAELSTROM_COMMAND].Storm_Guincum.onTrigger) == 'function')
        assert(hint[bahamut.zone.MAELSTROM_COMMAND].Storm_Guincum.onSpawnGraphic == nil, 'the hint draws no mark on Guincum')
        assert(quest.offers[3] == nil)

        for _, prog in ipairs({ 0, 1 }) do
            local row = findRow(quest.phases[prog], entryName)
            assert(row ~= nil, 'phase ' .. prog .. ' must arm the field trigger')
            assert(row.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and row.icon == bahamut.questIcon.HIDE)
            assert(row.push == true and row.talk == false)
        end

        for _, prog in ipairs({ 2, 3 }) do
            assert(findRow(quest.phases[prog], entryName) == nil, 'phase ' .. prog .. ' must not arm the field trigger')
        end

        assert(hasBareRow(quest.phases[0], bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM), 'accepting clears Guincum\'s mark')
        for _, talker in ipairs({ merlwyb, urianger }) do
            local row = findRow(quest.phases[1], talker.name)
            assert(row ~= nil and row.enpc == talker.class and row.icon == bahamut.questIcon.MAP and type(row.when) == 'function',
                talker.name .. ' carries one MAP row gated on its own talk')
        end

        assert(findRow(quest.phases[2], bahamut.enpcClass.ZANTHAEL).icon == bahamut.questIcon.MAP)
        local yshtola = findRow(quest.phases[3], yshtolaName)
        assert(yshtola.enpc == bahamut.enpcClass.YSHTOLA and yshtola.icon == bahamut.questIcon.PLATE)
        assert(hasBareRow(quest.phases[3], bahamut.enpcClass.ZANTHAEL), 'Zanthael stays talkable for the re-ride')
        for _, bystander in ipairs(bystanders) do
            assert(findRow(quest.phases[3], bystander.name) == nil, bystander.name .. ' carries no icon')
        end

        local markers = bahamut.journalMarker.anOfficerAndAWiseMan
        assert(quest.phases[0].markers[1] == markers.BATTLE_ENTRY and markers.BATTLE_ENTRY == 11150401)
        assert(quest.phases[1].markers[1].marker == markers.MERLWYB and markers.MERLWYB == 11150402)
        assert(quest.phases[1].markers[2].marker == markers.URIANGER and markers.URIANGER == 11150403)
        assert(quest.phases[2].markers[1] == markers.ZANTHAEL and markers.ZANTHAEL == 11150404)
        assert(quest.phases[3].markers[1] == markers.YSHTOLA and markers.YSHTOLA == 11150405)
        assert(next(quest.phases[4]) == nil and quest.phases[5] == nil, 'completion lands on journal phase 4')
    end)

    -- applyPhaseEnpcs writes every row and ENpc state is keyed by class and uniqueId, so a
    -- second row for the same talker would overwrite the first one's icon.
    it('declares each phase ENpc once per class and uniqueId', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        for prog = 0, 4 do
            local seen = {}
            for _, raw in ipairs(quest.phases[prog].enpcs or {}) do
                local row = type(raw) == 'table' and raw or { enpc = raw }
                local key = tostring(row.enpc) .. ':' .. tostring(row.uniqueId)
                assert(not seen[key], 'phase ' .. prog .. ' declares ' .. key .. ' twice')
                seen[key] = true
            end
        end
    end)

    it('clears each clearing talker\'s icon and marker on its own talk', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local flags = {}
        quest.getFlag = function(_, _, name) return flags[name] == true end
        local function rowsFor(name)
            local enpc = findRow(quest.phases[1], name)
            for _, marker in ipairs(quest.phases[1].markers) do
                if marker.marker == bahamut.journalMarker.anOfficerAndAWiseMan[name == merlwyb.name and 'MERLWYB' or 'URIANGER'] then
                    return enpc, marker
                end
            end
        end

        for _, talker in ipairs({ merlwyb, urianger }) do
            local enpc, marker = rowsFor(talker.name)
            assert(enpc.when({}, 20, {}) == true and marker.when({}, 20, {}) == true, talker.name .. ' is pending before the talk')
            flags[talker.flag] = true
            assert(enpc.when({}, 20, {}) == false and marker.when({}, 20, {}) == false, talker.name .. ' clears after the talk')
        end
    end)

    it('routes each talker and trigger only at its Prog', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local routes =
        {
            { bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum', { [0] = true, [10] = true } },
            { bahamut.zone.EASTERN_LA_NOSCEA, entryName,       { [10] = true, [20] = true } },
            { bahamut.zone.EASTERN_LA_NOSCEA, merlwyb.name,    { [20] = true } },
            { bahamut.zone.EASTERN_LA_NOSCEA, urianger.name,   { [20] = true } },
            { bahamut.zone.LIMSA_LOMINSA,     'Zanthael',      { [30] = true, [40] = true, [45] = true } },
            { bahamut.zone.SAILORS_WARD,      yshtolaName,     { [40] = true, [45] = true } },
        }
        for _, bystander in ipairs(bystanders) do
            routes[#routes + 1] = { bahamut.zone.SAILORS_WARD, bystander.name, { [40] = true, [45] = true } }
        end

        for _, route in ipairs(routes) do
            for _, prog in ipairs({ 0, 10, 20, 30, 40, 45, 50 }) do
                assert((sectionFor(quest, prog, route[1], route[2]) ~= nil) == (route[3][prog] == true),
                    route[2] .. ' routing at Prog ' .. prog)
            end
        end

        local duty = sectionFor(quest, 10, bahamut.zone.EASTERN_LA_NOSCEA, entryName).onPush
        local reentry = sectionFor(quest, 20, bahamut.zone.EASTERN_LA_NOSCEA, entryName).onPush
        assert(type(duty) == 'function' and type(reentry) == 'function' and duty ~= reentry,
            'Prog 10 asks into the duty and Prog 20 back into the clearing')
    end)

    -- Without Engineering Victory, Guincum's start talk is Engineering Victory's own offer.
    it('offers Engineering Victory instead without its prerequisite', function()
        local p = start({ withoutPrerequisite = true })
        officer(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(prerequisite):assertNoQuest(questId)
    end)

    for _, case in ipairs(
        {
            { name = 'below level 25',            options = { level = 24 } },
            { name = 'to a Disciple of the Hand', options = { mainSkill = 29 } },
        }) do
        it('refuses the offer and the hint ' .. case.name, function()
            local p = start(case.options)
            officer(p):expectNoDelegatedEvent(startEvent):expectNoDelegatedEvent('processEvent_hint'):assertNoQuest(questId)
        end)
    end

    it('refuses the offer and the hint to another company', function()
        local p = start()
        chat(p, '!setgc 3 11')
        officer(p):expectNoDelegatedEvent(startEvent):expectNoDelegatedEvent('processEvent_hint'):assertNoQuest(questId)
    end)

    -- Fails on a missing recruit gate: the orders would delegate processEventGUINCUMStart.
    for _, case in ipairs(
        {
            { name = 'without either recruit quest',      options = { recruitless = true } },
            { name = 'without The Mail Must Get Through', options = { missing = mail } },
            { name = 'without Arms Race',                 options = { missing = armsRace } },
        }) do
        it('answers with the hint and no orders ' .. case.name, function()
            local p = start(case.options)
            for _ = 1, 2 do
                officer(p):expectDelegatedEvent('processEvent_hint'):expectNoDelegatedEvent(startEvent)
                p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
            end
        end)
    end

    -- It Kills with Fire offers on the same officer to an enlisted level-30 member.
    it('offers An Officer and a Wise Man over It Kills with Fire to an enlisted member', function()
        local p = start({ level = 30 })
        chat(p, '!setgc 1 11')
        officer(p):expectDelegatedEvent(startEvent):expectNoDelegatedEvent('processEventGuincumStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
            :assertNoQuest(bahamut.quest.grandCompany.maelstrom.IT_KILLS_WITH_FIRE_LIMSA_LOMINSA)
        assert(progOf(p) == 10)
    end)

    -- Fails if the hint outranks the default-tier offer.
    it('lets It Kills with Fire outrank the hint for an enlisted member', function()
        local p = start({ level = 30, missing = mail })
        chat(p, '!setgc 1 11')
        officer(p):expectDelegatedEvent('processEventGuincumStart'):expectNoDelegatedEvent('processEvent_hint')
            :expectNoDelegatedEvent(startEvent)
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('leaves no quest when the orders answer ' .. answer, function()
            local p = start()
            officer(p):expectDelegatedEvent(startEvent)
            p:advanceEvent(answer):expectSucceeded():expectEnd():assertNoQuest(questId)
        end)
    end

    it('clears Guincum\'s offer mark and arms the hidden field trigger on accept', function()
        local p = start()
        -- The overlay only reaches a session whose zone-in completed, as a live one has.
        p.player:completeZoneIn()
        officer(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded()
            :expectQuestGraphic(p.app:scriptActorId(bahamut.zone.MAELSTROM_COMMAND, 'Storm_Guincum'), bahamut.questGraphic.NONE)
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 10)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        p:assertQuestEnpc(questId, bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, bahamut.questIcon.NONE)
    end)

    it('retries the orders for a run left at Prog 0', function()
        local p = start({ prog = 0 })
        officer(p):expectDelegatedEvent(startEvent):expectNoDelegatedEvent('processEvent_000')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 10, 'the retried orders move the Prog to 10')
    end)

    -- Each walkthrough player owns the one database fixture, so each case starts its own test.
    it('repeats Guincum\'s orders at Prog 10', function()
        local p = start()
        accept(p)
        officer(p):expectDelegatedEvent('processEvent_000'):expectNoDelegatedEvent(startEvent)
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    it('gives no report at Guincum after the duty', function()
        local p = start({ prog = 30 })
        officer(p):expectNoDelegatedEvent('processEvent_000'):expectNoDelegatedEvent(startEvent)
        assert(progOf(p) == 30)
    end)

    for _, prog in ipairs({ 30, 40, 45 }) do
        it('does not arm or route the field trigger at Prog ' .. prog, function()
            local p = start({ prog = prog })
            -- questEnpcFlag reports -1 for a row the current phase does not derive.
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, entryName)
            pushEntry(p):expectNoDelegatedEvent(dutyAsk):expectNoDelegatedEvent(joinAsk)
            p:assertPublicArea()
            assert(progOf(p) == prog)
        end)
    end

    for _, answer in ipairs({ 0, 2 }) do
        it('stays in the open field when the duty ask answers ' .. answer, function()
            local p = start()
            accept(p)
            pushEntry(p):expectSucceeded():expectDelegatedEvent(dutyAsk)
            p:advanceEvent(answer):expectSucceeded():expectNoDelegatedEvent('questBaseRewardSeting')
            p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea()
            assert(p:findDirector(directorPath) == 0, 'a declined ask must not create the director')
            assert(progOf(p) == 10)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        end)
    end

    it('retries an interrupted field join prompt', function()
        local p = start()
        accept(p)
        pushEntry(p):expectSucceeded():expectDelegatedEvent(dutyAsk)
        chat(p, '!release')
        p:assertPublicArea()
        assert(progOf(p) == 10)
        enterBattle(p)
    end)

    -- The push circle is the engine's, so the script's own gates are driven on the fixture.
    for _, prog in ipairs({ 10, 20 }) do
        it('ignores a Prog ' .. prog .. ' push off the post, knocked out, from a private area or off the floor', function()
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            local push = sectionFor(quest, prog, bahamut.zone.EASTERN_LA_NOSCEA, entryName).onPush
            quest.getProg = function() return prog end
            for _, case in ipairs(
                {
                    { name = '14 yalms east',  dx = 14.1, dy = 0,    dz = 0 },
                    { name = '14 yalms south', dx = 0,    dy = 0,    dz = -14.1 },
                    { name = '6 yalms above',  dx = 0,    dy = 6.1,  dz = 0 },
                    { name = '6 yalms below',  dx = 0,    dy = -6.1, dz = 0 },
                    { name = 'knocked out',    dx = 0,    dy = 0,    dz = 0,    dead = true },
                    { name = 'private area',   dx = 0,    dy = 0,    dz = 0,    privateArea = { name = pastArea, type = clearingType } },
                }) do
                local ended = 0
                local player =
                {
                    isDead = function() return case.dead == true end,
                    getPrivateArea = function() return case.privateArea end,
                    getPos = function()
                        return { [0] = fieldPost.x + case.dx, [1] = fieldPost.y + case.dy, [2] = fieldPost.z + case.dz, [3] = 0 }
                    end,
                    endEvent = function() ended = ended + 1 end,
                }
                withGlobals(
                    {
                        callClientFunction = function(_, _, _, _, name)
                            error(case.name .. ' must not reach ' .. tostring(name))
                        end,
                    }, push, player, {}, { isValid = function() return true end })
                assert(ended == 1, case.name .. ' ends the push event once')
            end
        end)
    end

    -- Drives the Prog 10 field push on the fixture: the ask answers `answer`, the party check
    -- reports `code`, and every client call, endEvent, refusal line and entry step is logged in order.
    local function runFieldPush(opts)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local push = sectionFor(quest, 10, bahamut.zone.EASTERN_LA_NOSCEA, entryName).onPush
        local log = {}
        local entered = {}
        quest.getProg = function() return opts.progAfterAsk or 10 end
        quest.createContentArea = function(_, _, name, entrants)
            log[#log + 1] = 'create:' .. name .. ':' .. #entrants
            return
            {
                getContentDirector = function()
                    return { startDirector = function(_, notice) log[#log + 1] = 'startDirector:' .. tostring(notice) end }
                end,
            }
        end
        local player =
        {
            getPos = function() return { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z, [3] = 0 } end,
            isDead = function() return false end,
            getPrivateArea = function() return nil end,
            getPartyEntrants = function()
                if opts.code then return nil, opts.code, 0x200 end

                return { { actorId = 0x100 } }
            end,
            sendMessage = function(_, _, _, text) log[#log + 1] = 'text:' .. text end,
            sendGameMessage = function(_, _, textId, messageType, param)
                assert(messageType == bahamut.messageType.SYSTEM, 'the refusal is a system line')
                log[#log + 1] = 'line:' .. textId .. ':' .. tostring(param)
            end,
            endEvent = function() log[#log + 1] = 'endEvent' end,
            addDirector = function() log[#log + 1] = 'addDirector' end,
            setLoginDirector = function() log[#log + 1] = 'setLoginDirector' end,
            kickEvent = function(_, _, name) log[#log + 1] = 'kick:' .. name end,
        }
        withGlobals(
            {
                getWorldMaster = function() return { actorId = 0x5FF80001 } end,
                callClientFunction = function(_, _, _, _, name)
                    log[#log + 1] = 'ask:' .. name
                    return opts.answer or 1
                end,
                getWorldManager = function()
                    return
                    {
                        changeZoneContent = function(_, _, _, x, y, z, rot, spawnType)
                            log[#log + 1] = 'enter'
                            entered = { x = x, y = y, z = z, rot = rot, spawnType = spawnType }
                        end,
                    }
                end,
            }, push, player, {}, { isValid = function() return true end })
        return table.concat(log, ' '), entered
    end

    -- Retail answers Yes to 'Duty calls' before the party refusal (wrGh7292CAo 12:17-12:21).
    for _, case in ipairs(
        {
            { code = 'partyTooLarge',  line = 'line:' .. bahamut.gameMessage.CONTENT_MEMBER_LIMIT .. ':3' },
            { code = 'memberNotReady', line = 'text:A party member is not ready to enter this duty.' },
        }) do
        it('refuses ' .. case.code .. ' after the Yes to the duty ask', function()
            local order = runFieldPush({ code = case.code })
            assert(order == 'ask:' .. dutyAsk .. ' endEvent ' .. case.line,
                'ask, end, then one refusal line and no instance; got ' .. order)
        end)
    end

    it('neither checks the party nor enters on a declined ask or a replaced run', function()
        local declined = runFieldPush({ answer = 0, code = 'partyTooLarge' })
        assert(declined == 'ask:' .. dutyAsk .. ' endEvent', 'a declined ask only ends; got ' .. declined)
        local replaced = runFieldPush({ progAfterAsk = 20, code = 'partyTooLarge' })
        assert(replaced == 'ask:' .. dutyAsk .. ' endEvent', 'a run that left Prog 10 only ends; got ' .. replaced)
    end)

    -- In the design: the entry faces the hollow (Rh8A4LBYxls 3:03).
    it('enters the duty at the post facing the hollow', function()
        local order, entered = runFieldPush({})
        assert(order == 'ask:' .. dutyAsk .. ' endEvent create:field:1 addDirector startDirector:false setLoginDirector kick:noticeEvent enter',
            'ask, end, create, then the director and the transfer; got ' .. order)
        assert(entered.x == fieldPost.x and entered.y == fieldPost.y and entered.z == fieldPost.z and entered.spawnType == 16)
        assert(entered.rot == 1.571, 'the entry faces the raiders, got rot ' .. tostring(entered.rot))
    end)

    -- The harness exposes no player position, so the landings are read off the fixture's handlers.
    it('lands the clearing return, the clearing re-entry and the Bridge ride at their posts', function()
        local function run(prog, zone, name, kind, player)
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            local handler = sectionFor(quest, prog, zone, name)[kind]
            local flags = { UriangerTalkDone = true }
            local warps = {}
            local handle = { isValid = function() return true end, updateENpcs = function() end }
            quest.getProg = function() return prog end
            -- A paid milestone skips the lift's wallet check.
            quest.getCharVar = function() return 1 end
            quest.getFlag = function(_, _, flag) return flags[flag] == true end
            quest.setFlag = function(_, _, flag, value) flags[flag] = value end
            quest.transition = function() return 'applied' end
            quest.kickNoticeDirector = function() end
            player.endEvent = function() end
            player.getQuest = function() return handle end
            local function record(kindName)
                return function(_, _, ...)
                    warps[#warps + 1] = { kind = kindName, args = { ... } }
                end
            end

            withGlobals(
                {
                    callClientFunction = function() return 1 end,
                    getWorldManager = function()
                        return
                        {
                            warpToPublicArea = record('public'),
                            warpToPrivateArea = record('private'),
                            changeZone = record('zone'),
                        }
                    end,
                }, handler, player, {}, handle)
            assert(#warps == 1, name .. ' warps once')
            return warps[1]
        end

        local back = run(20, bahamut.zone.EASTERN_LA_NOSCEA, merlwyb.name, 'onTrigger',
            { getPrivateArea = function() return { name = pastArea, type = clearingType } end })
        assert(back.kind == 'public' and table.concat(back.args, ',') ==
            table.concat({ clearingReturn.x, clearingReturn.y, clearingReturn.z, clearingReturn.rot }, ','),
            'the second talk loads back to the tunnel mouth')

        local reentry = run(20, bahamut.zone.EASTERN_LA_NOSCEA, entryName, 'onPush',
            {
                isDead = function() return false end,
                getPrivateArea = function() return nil end,
                getPos = function() return { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z, [3] = 0 } end,
            })
        assert(reentry.kind == 'private' and table.concat(reentry.args, ',') == table.concat(
                { pastArea, clearingType, clearingLanding.x, clearingLanding.y, clearingLanding.z, clearingLanding.rot }, ','),
            'the re-entry lands at the clearing landing')

        local lift = run(30, bahamut.zone.LIMSA_LOMINSA, 'Zanthael', 'onTrigger', {})
        assert(lift.kind == 'zone' and table.concat(lift.args, ',') == table.concat(
                { pastArea, bridgeType, 15, bridgeLanding.x, bridgeLanding.y, bridgeLanding.z, bridgeLanding.rot, bahamut.zone.SAILORS_WARD }, ','),
            'nq1 lands at the hall centre facing the dais')
    end)

    it('prints the objective, bind and 6 s timer lines with no engage line', function()
        local p = start()
        accept(p)
        enterBattle(p)

        -- No run shows an engage, wave or defeated-group line.
        local function tick(step)
            p:tickContentUpdate():drain()
            local lines = dutyLines(p)
            for _, textId in ipairs(
                {
                    bahamut.gameMessage.MOB_GROUP_ENGAGED,
                    bahamut.gameMessage.MOB_ENGAGED,
                    bahamut.gameMessage.MOB_GROUP_DEFEATED,
                    bahamut.gameMessage.MOB_DEFEATED,
                }) do
                assert(lineCount(lines, textId) == 0, step .. ': text ' .. textId .. ' must not be sent')
            end

            return lines
        end

        local lines = tick('entry')
        expectDutyLines(p, { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.gameMessage.BOUND_BY_DUTY }, 'entry')
        assert(lineCount(lines, bahamut.gameMessage.TIME_REMAINING) == 0, 'the timer line trails the objective')
        for _ = 2, 6 do
            lines = tick('before the timer')
            assert(lineCount(lines, bahamut.gameMessage.TIME_REMAINING) == 0, 'no timer line before 6 s')
        end

        tick('timer')
        expectDutyLines(p, { bahamut.gameMessage.TIME_REMAINING }, 'timer')

        for index = 0, raiderCount - 1 do
            p:damageMob(raiderBase + index, 999999)
        end

        for step = 1, winDelayTicks do
            lines = tick('hold ' .. step)
            for _, textId in ipairs(
                {
                    bahamut.gameMessage.UNBOUND_FROM_DUTY,
                    JOURNAL_UPDATED,
                    bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP,
                }) do
                assert(lineCount(lines, textId) == 0, 'hold ' .. step .. ': text ' .. textId .. ' waits for the win')
            end

            p:assertPrivateArea(contentName, 1)
            assert(progOf(p) == 10)
        end

        lines = tick('win')
        expectDutyLines(p, { bahamut.gameMessage.UNBOUND_FROM_DUTY, JOURNAL_UPDATED }, 'win')
        for _, textId in ipairs({ bahamut.gameMessage.OBTAIN_KEY_ITEM, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE }) do
            assert(lineCount(lines, textId) == 0, 'the win sends no text ' .. textId)
        end

        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPrivateArea(pastArea, clearingType):assertPhase(questId, 1)
        assert(progOf(p) == 20)
        assert(p.player:itemCount(bahamut.inventoryLocation.KEYITEMS, bahamut.item.BLACKENED_ACCUMULATOR) == 0,
            'the quest grants no key item')
        -- No run plays a scene here; processEvent_010 belongs to Com0l1.
        p:expectNoDelegatedEvent('processEvent_010')
    end)

    it('does not credit an old battle to a replacement quest, and a re-entry runs four fresh raiders', function()
        local p = start()
        accept(p)
        enterBattle(p)
        defeatRaiders(p, function()
            chat(p, '!quest remove ' .. questId)
            chat(p, '!quest add ' .. questId)
            p.player:seedCharVar(progName, 10)
        end)
        for _ = 1, winDelayTicks do
            p:tickContentUpdate():drain()
        end

        p:assertHasQuest(questId):assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea()
        assert(progOf(p) == 10, 'the replacement at the same step must not inherit the old victory')
        assert(p.player:getCharVar('Quest[' .. questId .. ']Milestone:battle:won') == 0)
        p.player:completeZoneIn()

        winBattle(p)
    end)

    it('wins, lands in the clearing and reports to Merlwyb then Urianger', function()
        local p = start()
        accept(p)
        winBattle(p)
        for _, name in ipairs({ merlwyb.name, urianger.name }) do
            assert(p.app:scriptActorId(bahamut.zone.EASTERN_LA_NOSCEA, name) == 0, name .. ' stands only inside the clearing')
        end

        reportInClearing(p, merlwyb, urianger)
    end)

    it('reports to Urianger then Merlwyb, with a repeat talk between', function()
        local p = startInClearing(20)
        talkInClearing(p, urianger.name):expectDelegatedEvent(urianger.event)
        p:advanceEvent():expectSucceeded():expectEnd()
        talkInClearing(p, urianger.name):expectDelegatedEvent('processEvent_005_uri_01'):expectNoDelegatedEvent(urianger.event)
        p:advanceEvent():expectSucceeded():expectEnd():assertPrivateArea(pastArea, clearingType)
        assert(progOf(p) == 20, 'a repeat talk does not count twice')
        p:assertQuestEnpc(questId, urianger.class, bahamut.questIcon.NONE, urianger.name)
        p:assertQuestEnpc(questId, merlwyb.class, bahamut.questIcon.MAP, merlwyb.name)
        talkInClearing(p, merlwyb.name):expectDelegatedEvent(merlwyb.event)
        expectWarped(p:advanceEvent():expectSucceeded():expectEnd())
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea():assertPhase(questId, 2)
        assert(progOf(p) == 30)
    end)

    it('answers a repeat Merlwyb talk before Urianger with her _01 line', function()
        local p = startInClearing(20)
        talkInClearing(p, merlwyb.name):expectDelegatedEvent(merlwyb.event)
        p:advanceEvent():expectSucceeded():expectEnd()
        talkInClearing(p, merlwyb.name):expectDelegatedEvent('processEvent_005_merlwyb_01'):expectNoDelegatedEvent(merlwyb.event)
        p:advanceEvent():expectSucceeded():expectEnd():assertPrivateArea(pastArea, clearingType)
        assert(progOf(p) == 20)
    end)

    it('does not mark a clearing talk for a run replaced while it is open', function()
        local p = startInClearing(20)
        talkInClearing(p, merlwyb.name):expectDelegatedEvent(merlwyb.event)
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 20)
        p:advanceEvent():expectSucceeded()
        p:assertNamedFlag(questId, merlwyb.flag, false)
        assert(progOf(p) == 20)
    end)

    -- A login inside the clearing keeps the plain instance, unlike a content area.
    it('keeps the first talks across the fence and asks back into the clearing at Prog 20', function()
        local p = startInClearing(20)
        talkInClearing(p, merlwyb.name):expectDelegatedEvent(merlwyb.event)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:trigger(actorIn(p, bahamut.zone.EASTERN_LA_NOSCEA, fenceName, pastArea, clearingType), 'exit', 'push'):expectSucceeded()
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea():assertPhase(questId, 1)
        assert(progOf(p) == 20, 'leaving the instance must not change Prog')
        p.player:completeZoneIn()

        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        pushEntry(p):expectSucceeded():expectDelegatedEvent(joinAsk):expectNoDelegatedEvent(dutyAsk)
        p:advanceEvent(0):expectSucceeded():assertPublicArea()
        pushEntry(p):expectSucceeded():expectDelegatedEvent(joinAsk)
        p:advanceEvent(1):expectSucceeded():assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPrivateArea(pastArea, clearingType)
        p.player:completeZoneIn()
        p:assertNamedFlag(questId, merlwyb.flag, true)
        p:assertQuestEnpc(questId, merlwyb.class, bahamut.questIcon.NONE, merlwyb.name)
        talkInClearing(p, merlwyb.name):expectDelegatedEvent('processEvent_005_merlwyb_01')
        p:advanceEvent():expectSucceeded()
    end)

    -- The pair has no spawn gate, so a player still inside at Prog 30 meets their default talk.
    it('leaves the clearing pair on their default talk at Prog 30 and walks out through the fence', function()
        local p = startInClearing(30)
        for _, talker in ipairs({ merlwyb, urianger }) do
            p:trigger(actorIn(p, bahamut.zone.EASTERN_LA_NOSCEA, talker.name, pastArea, clearingType), 'talkDefault', 'talk')
                :expectNoDelegatedEvent(talker.event):expectNoDelegatedEvent(talker.event .. '_01')
            assert(progOf(p) == 30)
        end

        p:trigger(actorIn(p, bahamut.zone.EASTERN_LA_NOSCEA, fenceName, pastArea, clearingType), 'exit', 'push'):expectSucceeded()
        p:assertZone(bahamut.zone.EASTERN_LA_NOSCEA):assertPublicArea():assertPhase(questId, 2)
        assert(progOf(p) == 30)
    end)

    it('marks Zanthael at Prog 30 and stays when the lift ask is declined', function()
        local p = startAtZanthael(30)
        p:assertQuestEnpc(questId, bahamut.enpcClass.ZANTHAEL, bahamut.questIcon.MAP)
        zanthael(p):expectDelegatedEvent('processEvent_elevator_nq1'):expectNoDelegatedEvent('processEvent_elevator_nq2')
        expectNotWarped(p:advanceEvent(0):expectSucceeded():expectEnd())
        p:assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
        assert(progOf(p) == 30)
    end)

    -- Fails if the arrival notice adds a line to the engine's own instance line.
    it('rides nq1 to the Bridge on journal phase 3 and prints the instance line on arrival', function()
        local p = startAtZanthael(30)
        zanthael(p):expectDelegatedEvent('processEvent_elevator_nq1')
        expectWarped(p:advanceEvent(1):expectSucceeded():expectEnd())
        assert(messageCount(p, nil, 0x04, JOURNAL_UPDATED) == 1, 'the ride writes the journal once')
        local warpLines = instanceLines(p)
        p:assertZone(bahamut.zone.SAILORS_WARD):assertPrivateArea(pastArea, bridgeType):assertPhase(questId, 3)
        assert(progOf(p) == 40)
        p.player:completeZoneIn()
        p:trigger(findDirectorOrFail(p), 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(warpLines + instanceLines(p) == 1, 'the arrival prints You have entered an instance. once')
        p:assertQuestEnpc(questId, bahamut.enpcClass.YSHTOLA, bahamut.questIcon.PLATE, yshtolaName)
    end)

    it('retries an interrupted nq1 ride at Prog 30', function()
        local p = startAtZanthael(30)
        zanthael(p):expectDelegatedEvent('processEvent_elevator_nq1')
        chat(p, '!release')
        p:assertHasQuest(questId):assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
        assert(progOf(p) == 30)
        rideToBridge(p, 'processEvent_elevator_nq1')
        assert(progOf(p) == 40)
    end)

    it('still ends the faded nq1 scene with a Mizzenmast warp for a replaced run', function()
        local p = startAtZanthael(30)
        zanthael(p):expectDelegatedEvent('processEvent_elevator_nq1')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 30)
        expectWarped(p:advanceEvent(1):expectSucceeded())
        p:assertHasQuest(questId):assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
        assert(progOf(p) == 30, 'the replacement does not ride on the old scene')
    end)

    -- Fails if a Prog 45 arrival on the Bridge settles: the reward window would open there.
    for _, prog in ipairs({ 40, 45 }) do
        it('re-rides nq2 to the Bridge at Prog ' .. prog .. ' without a transition or a payment', function()
            local p = startAtZanthael(prog)
            if prog == 45 then
                -- A stale exit mark from an interrupted landing still never pays on the Bridge.
                p.player:seedCharVar('Quest[' .. questId .. ']ExitWarped', 1)
            end

            zanthael(p):expectDelegatedEvent('processEvent_elevator_nq2'):expectNoDelegatedEvent('processEvent_elevator_nq1')
            expectWarped(p:advanceEvent(1):expectSucceeded():expectEnd())
            assert(messageCount(p, nil, 0x04, JOURNAL_UPDATED) == 0, 'the re-ride writes no journal line')
            local warpLines = instanceLines(p)
            p:assertZone(bahamut.zone.SAILORS_WARD):assertPrivateArea(pastArea, bridgeType):assertPhase(questId, 3)
            assert(progOf(p) == prog)
            p.player:completeZoneIn()
            p:trigger(findDirectorOrFail(p), 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
            p:advanceEvent():expectSucceeded():expectEnd():expectNoDelegatedEvent('sqrwa')
            assert(warpLines == 1 and instanceLines(p) == 0, 'the re-ride prints one native instance line and none by hand')
            assert(settlementLines(p) == 0, 'the Bridge arrival pays nothing')
            p:assertHasQuest(questId):assertNamedFlag(questId, 'ExitWarped', false)
            assert(progOf(p) == prog)
        end)
    end

    -- Fails if a full wallet can ride onto the Bridge, where Y'shtola's refused talk is the only exit.
    it('refuses the lift at a full seal wallet before any scene', function()
        local p = startAtZanthael(30)
        chat(p, '!addcurrency ' .. sealItem .. ' 9800')
        zanthael(p):expectEnd():expectNoDelegatedEvent('processEvent_elevator_nq1')
        expectNotWarped(p)
        p:assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
        assert(progOf(p) == 30)
    end)

    for _, prog in ipairs({ 40, 45 }) do
        it('plays the four Bridge bystanders with no extra argument at Prog ' .. prog, function()
            local p = startOnBridge({ prog = prog })
            for _, bystander in ipairs(bystanders) do
                assert(p.app:scriptActorId(bahamut.zone.SAILORS_WARD, bystander.name) == 0, bystander.name .. ' stands only on the Bridge')
                talkOnBridge(p, bystander.name):expectDelegatedEvent(bystander.event)
                assert(#delegatedNumbers(p, bystander.event) == 0, bystander.event .. ' takes no extra argument')
                p:advanceEvent():expectSucceeded()
                assert(progOf(p) == prog)
                p:assertPrivateArea(pastArea, bridgeType)
            end
        end)
    end

    for _, case in ipairs(
        {
            { name = 'without the sibling fifth quests', completed = {},                                                         arg = 0 },
            {
                name = 'once both sibling fifth quests are complete',
                completed = { bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR, bahamut.quest.grandCompany.immortalFlames.BURNING_MAN },
                arg = 1,
            },
            { name = 'after only Their Finest Hour',     completed = { bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR }, arg = 0 },
            { name = 'after only Burning Man',           completed = { bahamut.quest.grandCompany.immortalFlames.BURNING_MAN },  arg = 0 },
        }) do
        it('passes ' .. case.arg .. ' to Y\'shtola\'s talk ' .. case.name, function()
            local p = startOnBridge({ prog = 40, completed = case.completed })
            finalTalk(p)
            local args = delegatedNumbers(p, 'processEvent_015')
            assert(#args == 1 and args[1] == case.arg, 'processEvent_015 must carry ' .. case.arg)
        end)
    end

    -- Y'shtola's talk on the fixture's section handler, logging each client call, endEvent, transition,
    -- flag, kick and warp in order. duringTalk changes the world while the scene is open.
    local function runYshtola(opts)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local talk = sectionFor(quest, 40, bahamut.zone.SAILORS_WARD, yshtolaName).onTrigger
        assert(type(talk) == 'function', 'Y\'shtola must talk at Prog 40')
        local log = {}
        local warp
        local state = { prog = opts.prog or 40, valid = true, zoneId = bahamut.zone.SAILORS_WARD, area = { name = pastArea, type = bridgeType } }
        local handle = { isValid = function() return state.valid end, updateENpcs = function() end }
        quest.getProg = function() return state.prog end
        quest.getCharVar = function() return opts.paid and 1 or 0 end
        quest.setFlag = function(_, _, name, value) log[#log + 1] = 'flag:' .. name .. '=' .. tostring(value) end
        quest.transition = function(_, _, spec)
            log[#log + 1] = 'transition:' .. spec.prog.from .. '>' .. spec.prog.to
            state.prog = spec.prog.to
            return 'applied'
        end
        quest.kickNoticeDirector = function(_, _, options) log[#log + 1] = 'kick:' .. options.zoneId end
        local player =
        {
            hasCompletedQuest = function() return false end,
            endEvent = function() log[#log + 1] = 'endEvent' end,
            getQuest = function() return not state.removed and handle or nil end,
            getZoneId = function() return state.zoneId end,
            getPrivateArea = function() return state.area end,
        }
        withCheck(function(_, reward)
            assert(not opts.paid, 'a paid milestone skips admission')
            assert(reward.seal_amount == 300, 'admission checks the 300 Storm Seals')
            return opts.checked == false and bahamut.invError.SUCCESS + 1 or bahamut.invError.SUCCESS
        end, function()
            withGlobals(
                {
                    callClientFunction = function(_, _, _, _, event, ...)
                        log[#log + 1] = table.concat({ event, ... }, ',')
                        if opts.duringTalk then opts.duringTalk(state) end
                    end,
                    wait = function() error('the Bridge exit must not wait') end,
                    getWorldManager = function()
                        return
                        {
                            changeZone = function(_, _, name, level, spawnType, x, y, z, rot, zoneId)
                                log[#log + 1] = 'changeZone:' .. zoneId .. ':' .. tostring(name) .. ':' .. level
                                warp = { spawnType = spawnType, x = x, y = y, z = z, rot = rot }
                            end,
                        }
                    end,
                }, talk, player, {}, handle)
        end)
        return table.concat(log, ' '), warp
    end

    local ride = 'changeZone:' .. bahamut.zone.LIMSA_LOMINSA .. ':nil:0'

    it('marks the exit, kicks the landing notice and rides to the Mizzenmast as Y\'shtola\'s talk closes', function()
        local order, warp = runYshtola({})
        assert(order == 'processEvent_015,0 endEvent transition:40>45 flag:ExitWarped=true kick:' ..
            bahamut.zone.LIMSA_LOMINSA .. ' ' .. ride, 'talk, end, advance, mark, kick, then warp; got ' .. order)
        assert(warp.spawnType == 15 and warp.x == mizzenmastLanding.x and warp.y == mizzenmastLanding.y and
            warp.z == mizzenmastLanding.z and warp.rot == mizzenmastLanding.rot, 'the exit lands ahead of Zanthael')
    end)

    it('replays Y\'shtola at Prog 45 and exits again without a transition', function()
        local order = runYshtola({ prog = 45 })
        assert(order == 'processEvent_015,0 endEvent flag:ExitWarped=true kick:' .. bahamut.zone.LIMSA_LOMINSA ..
            ' ' .. ride, 'got ' .. order)
    end)

    for _, case in ipairs(
        {
            { name = 'replaced', change = function(state) state.valid = false end },
            { name = 'removed',  change = function(state) state.removed = true end },
        }) do
        it('still leaves the Bridge unpaid and unkicked for a run ' .. case.name .. ' during Y\'shtola\'s talk', function()
            local order = runYshtola({ duringTalk = case.change })
            assert(order == 'processEvent_015,0 endEvent ' .. ride, 'a stale run rides out with no mark or notice; got ' .. order)
        end)
    end

    it('skips the exit for a player no longer on the Bridge when the talk closes', function()
        local order = runYshtola(
            {
                duringTalk = function(state)
                    state.zoneId = bahamut.zone.LIMSA_LOMINSA
                    state.area = nil
                end,
            })
        assert(order == 'processEvent_015,0 endEvent', 'got ' .. order)
    end)

    it('refuses Y\'shtola\'s talk before the scene when the seal wallet cannot take the reward', function()
        local order = runYshtola({ checked = false })
        assert(order == 'endEvent', 'a refused admission only ends the event; got ' .. order)
        local paid = runYshtola({ paid = true, prog = 45 })
        assert(paid:find('processEvent_015,0 ', 1, true) == 1, 'a paid milestone still plays the talk; got ' .. paid)
    end)

    -- quest.onNotice on the fixture, logging each client call, flag write, line, endEvent and transition.
    local function runNotice(opts)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local log = {}
        local flags = {}
        for name, value in pairs(opts.flags or {}) do flags[name] = value end

        local handle = { isValid = function() return true end, updateENpcs = function() end }
        quest.getProg = function() return opts.prog end
        quest.getCharVar = function() return opts.paid and 1 or 0 end
        quest.getFlag = function(_, _, name) return flags[name] == true end
        quest.setFlag = function(_, _, name, value)
            flags[name] = value
            log[#log + 1] = 'flag:' .. name .. '=' .. tostring(value)
        end
        quest.transition = function(_, _, spec)
            log[#log + 1] = 'transition:' .. spec.milestone
            return 'queued'
        end
        local player =
        {
            getQuest = function() return not opts.removed and handle or nil end,
            getZoneId = function() return opts.zoneId end,
            getPrivateArea = function() return opts.area end,
            endEvent = function() log[#log + 1] = 'endEvent' end,
            sendGameMessage = function(_, _, textId) log[#log + 1] = 'line:' .. textId end,
        }
        withCheck(function()
            assert(not opts.paid, 'a paid milestone skips admission')
            return opts.checked == false and bahamut.invError.SUCCESS + 1 or bahamut.invError.SUCCESS
        end, function()
            withGlobals(
                {
                    getWorldMaster = function() return { actorId = 0x5FF80001 } end,
                    callClientFunction = function(_, _, _, _, event, ...)
                        log[#log + 1] = table.concat({ event, ... }, ',')
                    end,
                }, quest.onNotice, player, handle, {})
        end)
        return table.concat(log, ' ')
    end

    local onBridge = { zoneId = bahamut.zone.SAILORS_WARD, area = { name = pastArea, type = bridgeType } }
    local atMizzenmast = { zoneId = bahamut.zone.LIMSA_LOMINSA, area = nil }

    for _, case in ipairs(
        {
            {
                name = 'sends no instance line by hand on a Bridge arrival',
                opts = { prog = 40, at = onBridge },
                want = 'questBaseRewardSeting endEvent',
            },
            {
                name = 'never settles a Prog 45 arrival on the Bridge, even with an exit mark',
                opts = { prog = 45, flags = { ExitWarped = true }, at = onBridge },
                want = 'questBaseRewardSeting flag:ExitWarped=false endEvent',
            },
            {
                name = 'never settles a Prog 45 landing without the exit mark',
                opts = { prog = 45, at = atMizzenmast },
                want = 'questBaseRewardSeting endEvent',
            },
            {
                name = 'opens the reward window and settles on the exit landing',
                opts = { prog = 45, flags = { ExitWarped = true }, at = atMizzenmast },
                want = 'questBaseRewardSeting flag:ExitWarped=false sqrwa,1891,1,1,5 endEvent transition:completion:event',
            },
            {
                name = 'retries a paid completion without another reward window',
                opts = { prog = 45, flags = { ExitWarped = true }, at = atMizzenmast, paid = true },
                want = 'questBaseRewardSeting flag:ExitWarped=false endEvent transition:completion:event',
            },
            {
                name = 'keeps Prog 45 when the landing wallet cannot take the reward',
                opts = { prog = 45, flags = { ExitWarped = true }, at = atMizzenmast, checked = false },
                want = 'questBaseRewardSeting flag:ExitWarped=false endEvent',
            },
            {
                name = 'only lifts the veil for a removed run',
                opts = { prog = 45, flags = { ExitWarped = true }, at = atMizzenmast, removed = true },
                want = 'questBaseRewardSeting endEvent',
            },
        }) do
        it('notice ' .. case.name, function()
            case.opts.zoneId = case.opts.at.zoneId
            case.opts.area = case.opts.at.area
            local order = runNotice(case.opts)
            assert(order == case.want, 'expected ' .. case.want .. '; got ' .. order)
        end)
    end

    it('completes the full production offer, duty, clearing, Bridge and Mizzenmast route', function()
        finish(readyToFinish())
    end)

    it('refuses Y\'shtola\'s talk at a full seal wallet and keeps her mark', function()
        local p = readyToFinish()
        chat(p, '!addcurrency ' .. sealItem .. ' 9800')
        talkOnBridge(p, yshtolaName):expectEnd():expectNoDelegatedEvent('processEvent_015'):assertHasQuest(questId)
            :assertQuestEnpc(questId, bahamut.enpcClass.YSHTOLA, bahamut.questIcon.PLATE, yshtolaName)
        assert(progOf(p) == 40, 'a refused wallet keeps the talk open')
        assert(p.player:getCharVar(milestoneName) == 0, 'a refused wallet must not mark the reward as paid')
        chat(p, '!delcurrency ' .. sealItem .. ' 200')
        finish(p)
    end)

    it('keeps Prog 45 after a refused landing and settles after the nq2 round trip', function()
        local p = readyToFinish()
        hearYshtola(p)
        chat(p, '!addcurrency ' .. sealItem .. ' 9800')
        openLandingNotice(p):expectEnd():expectNoDelegatedEvent('sqrwa'):assertHasQuest(questId)
        assert(progOf(p) == 45 and settlementLines(p) == 0, 'a refused landing pays nothing')
        zanthael(p):expectEnd():expectNoDelegatedEvent('processEvent_elevator_nq2')
        expectNotWarped(p)
        chat(p, '!delcurrency ' .. sealItem .. ' 200')

        rideToBridge(p, 'processEvent_elevator_nq2')
        assert(progOf(p) == 45)
        hearYshtola(p)
        settleOnLanding(p)
    end)

    it('leaves on Y\'shtola\'s talk after a bystander talk', function()
        local p = readyToFinish()
        talkOnBridge(p, bystanders[1].name):expectDelegatedEvent(bystanders[1].event)
        expectNotWarped(p:advanceEvent():expectSucceeded())
        assert(progOf(p) == 40)
        finish(p)
    end)

    it('grants only once and offers no ride after completion', function()
        local p = readyToFinish()
        finish(p)
        zanthael(p):expectNoDelegatedEvent('processEvent_elevator_nq1'):expectNoDelegatedEvent('processEvent_elevator_nq2')
            :assertNoQuest(questId)
        assert(settlementLines(p) == 0)
    end)

    it('retries an interrupted Y\'shtola talk without another battle', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!release')
        p:assertHasQuest(questId):assertZone(bahamut.zone.SAILORS_WARD):assertPrivateArea(pastArea, bridgeType)
        assert(progOf(p) == 40)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    it('leaves the Bridge unpaid when removed during Y\'shtola\'s talk', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!quest remove ' .. questId)
        expectWarped(p:advanceEvent():expectSucceeded())
        p:assertNoQuest(questId):assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea()
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0 and messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('refuses a replacement run while Y\'shtola\'s talk is open and rides it out unpaid', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 40)
        expectWarped(p:advanceEvent():expectSucceeded())
        assert(settlementLines(p) == 0)
        p:assertZone(bahamut.zone.LIMSA_LOMINSA):assertPublicArea():assertHasQuest(questId)
        p:assertNamedFlag(questId, 'ExitWarped', false)
        assert(progOf(p) == 40 and settlementLines(p) == 0, 'the replacement neither advances nor pays')
    end)

    describe('content script', function()
        local starterId = 0x100
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001
        local spawnIds = bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA
        local boundaryRadius = 45

        -- One module load per case; the mocks record every send, grant, engage, warp and transition.
        local function load(opts)
            opts = opts or {}
            local rec = { ops = {}, spawns = {}, noLink = {} }
            local hp = {}
            local mobs = {}
            local forgotten = {}
            local area

            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local mob = { actorId = mobBase + #rec.spawns - 1, engaged = false }
                mob.changeState = function() end
                mob.isEngaged = function(self) return self.engaged end
                mob.setMobMod = function(self, modifier, value)
                    if modifier == bahamut.mobModifier.NO_LINK then rec.noLink[self.actorId] = value end
                end
                hp[mob.actorId] = 1
                mobs[mob.actorId] = mob
                area.mobs[#area.mobs + 1] = mob
                return mob
            end
            worldManager.warpToPublicArea = function(_, player, x, y, z, rot)
                rec.ops[#rec.ops + 1] = { tag = 'eject', player = player, x = x, y = y, z = z, rot = rot }
            end
            worldManager.warpToPrivateArea = function(_, player, name, level, x, y, z, rot)
                rec.ops[#rec.ops + 1] = { tag = 'private', player = player, name = name, level = level, x = x, y = y, z = z, rot = rot }
            end

            local env = setmetatable(
                {
                    getWorldManager = function() return worldManager end,
                    getWorldMaster = function() return { actorId = masterId } end,
                    attentionMessage = function(_, id, param)
                        rec.ops[#rec.ops + 1] = { tag = 'attention', id = id, param = param }
                    end,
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
                                giveKeyItem = function(_, itemId)
                                    rec.ops[#rec.ops + 1] = { tag = 'keyItem', itemId = itemId }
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

            local questRun = { valid = true }
            questRun.isValid = function(self) return self.valid end
            questRun.transition = function(_, change)
                rec.ops[#rec.ops + 1] =
                {
                    tag = 'transition',
                    from = change.prog.from,
                    to = change.prog.to,
                    milestone = change.milestone,
                    phase = change.journal and change.journal.phase,
                    cause = change.cause,
                }
                return opts.transitionResult or 'applied'
            end
            questRun.updateENpcs = function() end

            local starter =
            {
                actorId = starterId,
                dead = false,
                prog = 10,
                pos = { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z, [3] = 0.000 },
            }
            starter.isDead = function(self) return self.dead end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getQuest = function() return questRun end
            starter.getCharVar = function(self, name) return name == progName and self.prog or nil end
            starter.getPos = function(self) return self.pos end
            starter.getActorInInstance = function(_, actorId)
                local value = hp[actorId]
                return value ~= nil and not forgotten[actorId] and { getHP = function() return value end } or nil
            end

            local director = { addMember = function() end, startContentGroup = function() end }
            area = { contentAreaId = 1, runId = 1, mobs = {} }
            area.getMobs = function(self) return self.mobs end
            area.getContentDirector = function() return director end
            area.sendGameMessage = function(_, _, id, _, param, count)
                rec.ops[#rec.ops + 1] = { tag = 'msg', id = id, param = param, count = count }
            end
            area.sendGameMessageLocalizedDisplayName = function(_, _, id, _, displayId)
                rec.ops[#rec.ops + 1] = { tag = 'msgLoc', id = id, displayId = displayId }
            end
            area.contentFinished = function()
                rec.ops[#rec.ops + 1] = { tag = 'finished' }
            end

            content.onCreate(starter, area, director)
            starter.privateArea = { name = contentName, type = 1, instance = 1 }

            -- Drops the mob from getMobs with its HP left at 1.
            local function vanish(actorId)
                for index, mob in ipairs(area.mobs) do
                    if mob.actorId == actorId then
                        table.remove(area.mobs, index)
                        break
                    end
                end
            end

            -- Also leaves the actor unresolvable in the instance.
            local function forget(actorId)
                vanish(actorId)
                forgotten[actorId] = true
            end

            local function kill(actorId)
                hp[actorId] = 0
                forgotten[actorId] = nil
                vanish(actorId)
            end

            return
            {
                rec = rec,
                area = area,
                mobs = mobs,
                starter = starter,
                content = content,
                questRun = questRun,
                kill = kill,
                vanish = vanish,
                forget = forget,
                killAll = function()
                    for index = 0, raiderCount - 1 do kill(mobBase + index) end
                end,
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

        local function dutyOps(rec)
            local found = {}
            for _, op in ipairs(rec.ops) do
                if op.tag == 'msg' or op.tag == 'msgLoc' or op.tag == 'attention' then
                    found[#found + 1] = op
                end
            end

            return found
        end

        -- The lines after `seen` match `expected` field for field; returns the new count.
        local function expectLines(rec, seen, expected, step)
            local got = dutyOps(rec)
            assert(#got == seen + #expected,
                step .. ': expected ' .. #expected .. ' new lines, got ' .. (#got - seen))
            for index, want in ipairs(expected) do
                local line = got[seen + index]
                for key, value in pairs(want) do
                    assert(line[key] == value, step .. ' line ' .. index .. ': ' .. key .. ' expected ' ..
                        tostring(value) .. ', got ' .. tostring(line[key]))
                end
            end

            return #got
        end

        local function unboundCount(rec)
            local count = 0
            for _, op in ipairs(opsTagged(rec, 'msg')) do
                if op.id == bahamut.gameMessage.UNBOUND_FROM_DUTY then
                    count = count + 1
                end
            end

            return count
        end

        -- Op tags from index `first` on, without engage ops.
        local function tagsFrom(rec, first)
            local tags = {}
            for index = first, #rec.ops do
                local op = rec.ops[index]
                if op.tag ~= 'engage' then
                    tags[#tags + 1] = op.tag == 'msg' and op.id == bahamut.gameMessage.UNBOUND_FROM_DUTY and 'unbound' or op.tag
                end
            end

            return table.concat(tags, ',')
        end

        -- The tick after the last kill starts the hold, so the win runs winDelayTicks ticks later.
        local function startHold(w)
            w.tick()
            w.killAll()
            w.tick()
            assert(#opsTagged(w.rec, 'transition') == 0 and #opsTagged(w.rec, 'finished') == 0, 'the last kill starts the hold')
        end

        -- The win journals once and lands only the starter in the clearing.
        local function assertWon(rec, step)
            local transitions = opsTagged(rec, 'transition')
            assert(#transitions == 1 and transitions[1].from == 10 and transitions[1].to == 20 and
                transitions[1].milestone == 'battle:won' and transitions[1].phase == 1 and transitions[1].cause == 'immediate',
                step .. ' moves the run to Prog 20 once')
            local landings = opsTagged(rec, 'private')
            assert(#landings == 1 and #opsTagged(rec, 'eject') == 0, step .. ' lands in the clearing once')
            local landing = landings[1]
            assert(landing.player.actorId == starterId, step .. ' warps only the starter')
            assert(landing.name == pastArea and landing.level == clearingType and landing.x == clearingLanding.x and
                landing.y == clearingLanding.y and landing.z == clearingLanding.z and landing.rot == clearingLanding.rot,
                step .. ' lands at the clearing landing')
            assert(#opsTagged(rec, 'finished') == 1 and unboundCount(rec) == 1, step .. ' unbinds once')
            assert(#opsTagged(rec, 'keyItem') == 0 and #opsTagged(rec, 'attention') == 0, step .. ' grants and toasts nothing')
        end

        local function assertFailEject(rec, step)
            local ejects = opsTagged(rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == failEject.x and ejects[1].y == failEject.y and
                ejects[1].z == failEject.z and ejects[1].rot == failEject.rot, step .. ' ejects past the entry circle once')
            assert(#opsTagged(rec, 'finished') == 1 and unboundCount(rec) == 1, step .. ' unbinds once')
            assert(#opsTagged(rec, 'transition') == 0 and #opsTagged(rec, 'private') == 0, step .. ' earns nothing')
        end

        -- The engine test reads NO_LINK off the published raiders; this pins the script's request.
        it('spawns four unlinked raiders and prints the objective, bind and 6 s timer lines', function()
            local w = load()
            assert(#w.rec.spawns == raiderCount and w.rec.spawns[1] == spawnIds.UNRULY_RAIDER_1 and
                w.rec.spawns[2] == spawnIds.UNRULY_RAIDER_2 and w.rec.spawns[3] == spawnIds.UNRULY_RAIDER_3 and
                w.rec.spawns[4] == spawnIds.UNRULY_RAIDER_4)
            for index = 0, raiderCount - 1 do
                assert(w.rec.noLink[mobBase + index] == 1, 'raider ' .. index .. ' must not link natively')
            end

            w.tick()
            local seen = expectLines(w.rec, 0,
                {
                    { tag = 'msg', id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = bahamut.displayName.UNRULY_RAIDER, count = raiderCount },
                    { tag = 'msg', id = bahamut.gameMessage.BOUND_BY_DUTY },
                }, 'entry')
            w.tick(5)
            seen = expectLines(w.rec, seen, {}, 'the timer line waits 6 s')
            w.tick()
            seen = expectLines(w.rec, seen, { { tag = 'msg', id = bahamut.gameMessage.TIME_REMAINING, param = 30 } }, 'timer')
            w.tick(3)
            expectLines(w.rec, seen, {}, 'the raiders wait quietly')
            assert(#opsTagged(w.rec, 'engage') == 0, 'no raider is engaged before it is attacked')
        end)

        for _, how in ipairs({ 'vanish', 'forget' }) do
            it('does not count a raider that leaves the mob list alive (' .. how .. ') as a kill', function()
                local w = load()
                w.tick()
                for index = 0, raiderCount - 2 do w.kill(mobBase + index) end

                w[how](mobBase + raiderCount - 1)
                w.tick(winDelayTicks + 2)
                assert(#opsTagged(w.rec, 'transition') == 0 and #opsTagged(w.rec, 'finished') == 0,
                    'a removal neither wins nor ends the duty')

                w.kill(mobBase + raiderCount - 1)
                w.tick()
                w.tick(winDelayTicks)
                assertWon(w.rec, 'the real kill')
            end)
        end

        it('pulls the idle raiders onto the starter once one is engaged, with no engage line', function()
            local w = load()
            w.tick(4)
            assert(#opsTagged(w.rec, 'engage') == 0, 'an unattacked group stands idle')
            w.mobs[mobBase + 2].engaged = true
            w.tick()
            local engages = opsTagged(w.rec, 'engage')
            assert(#engages == raiderCount - 1, 'the three idle raiders join their engaged partner')
            for _, engage in ipairs(engages) do
                assert(engage.actor ~= mobBase + 2 and engage.target == starterId)
            end

            w.tick(3)
            assert(#opsTagged(w.rec, 'engage') == raiderCount - 1, 'each partner is pulled once')
            for _, op in ipairs(w.rec.ops) do
                assert(op.tag ~= 'msgLoc' and op.id ~= bahamut.gameMessage.MOB_GROUP_ENGAGED and
                    op.id ~= bahamut.gameMessage.MOB_ENGAGED, 'the pull sends no engage line')
            end
        end)

        it('holds the win 7 s, then unbinds, journals, finishes and lands the starter in the clearing', function()
            local w = load()
            startHold(w)
            w.tick(winDelayTicks - 1)
            assert(#opsTagged(w.rec, 'transition') == 0 and #opsTagged(w.rec, 'finished') == 0,
                'the win waits ' .. winDelayTicks .. ' s after the last kill')
            local winFrom = #w.rec.ops + 1
            w.tick()
            assert(tagsFrom(w.rec, winFrom) == 'unbound,transition,finished,private',
                'the win runs unbind, journal, finish, then the clearing landing: got ' .. tagsFrom(w.rec, winFrom))
            assertWon(w.rec, 'the win')
            w.tick(3)
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'transition') == 1, 'a won run stays quiet')
        end)

        it('ignores a knockout, the boundary and the time limit during the win hold', function()
            local ko = load()
            startHold(ko)
            ko.starter.dead = true
            ko.tick(winDelayTicks)
            assertWon(ko.rec, 'a knockout in the hold')

            local strayed = load()
            startHold(strayed)
            strayed.starter.pos = { [0] = fieldPost.x + boundaryRadius + 30, [1] = fieldPost.y, [2] = fieldPost.z, [3] = 1.500 }
            strayed.tick(winDelayTicks)
            assertWon(strayed.rec, 'a stray past the boundary in the hold')

            local late = load()
            -- Elapsed 1798 s at the hold, so the 1800 s limit falls inside it.
            late.tick(1797)
            late.killAll()
            late.tick()
            late.tick(winDelayTicks - 1)
            assert(#opsTagged(late.rec, 'finished') == 0, 'the time limit does not fail a won fight')
            late.tick()
            assertWon(late.rec, 'a win past the limit')
        end)

        it('ejects without the win when the run is replaced or leaves Prog 10 during the hold', function()
            local replaced = load()
            startHold(replaced)
            replaced.questRun.valid = false
            replaced.tick()
            assertFailEject(replaced.rec, 'a replaced run')
            replaced.tick(winDelayTicks)
            assert(#opsTagged(replaced.rec, 'transition') == 0 and #opsTagged(replaced.rec, 'finished') == 1)

            local moved = load()
            startHold(moved)
            moved.starter.prog = 20
            moved.tick()
            assertFailEject(moved.rec, 'Prog 20 in the hold')
        end)

        it('keeps the won fight on an abort during the hold', function()
            local w = load()
            startHold(w)
            w.content.onAbort(w.starter, w.area)
            w.content.onAbort(w.starter, w.area)
            assertWon(w.rec, 'an abort in the hold')
        end)

        it('ejects past the push circle when the win transition is refused', function()
            local w = load({ transitionResult = 'refused' })
            startHold(w)
            w.tick(winDelayTicks)
            assert(#opsTagged(w.rec, 'transition') == 1 and #opsTagged(w.rec, 'private') == 0)
            local ejects = opsTagged(w.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == failEject.x and ejects[1].z == failEject.z, 'a refused win ejects past the circle')
        end)

        it('reminds at 20, 10 and 5 minutes remaining once each', function()
            local w = load()
            local function remindersAt(minutes)
                local found = 0
                for _, op in ipairs(opsTagged(w.rec, 'msg')) do
                    if op.id == bahamut.gameMessage.TIME_REMAINING and op.param == minutes then
                        found = found + 1
                    end
                end

                return found
            end

            w.tick(599)
            assert(remindersAt(30) == 1 and remindersAt(20) == 0, 'no reminder before 10 minutes elapse')
            w.tick()
            assert(remindersAt(20) == 1, 'the 20 minute reminder fires at 600 s')
            w.tick(600)
            assert(remindersAt(10) == 1, 'the 10 minute reminder fires at 1200 s')
            w.tick(300)
            assert(remindersAt(5) == 1, 'the 5 minute reminder fires at 1500 s')
            w.tick(299)
            assert(remindersAt(20) == 1 and remindersAt(10) == 1 and remindersAt(5) == 1, 'each reminder fires once')
            assert(#opsTagged(w.rec, 'finished') == 0, 'the reminders run out before the limit')
        end)

        it('ejects past the push circle on timeout, abort, the boundary and a replaced run, and leaves a knockout in place', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#opsTagged(w.rec, 'finished') == 0)
            w.tick()
            assertFailEject(w.rec, 'the timeout')

            local aborted = load()
            aborted.tick()
            aborted.content.onAbort(aborted.starter, aborted.area)
            aborted.content.onAbort(aborted.starter, aborted.area)
            assertFailEject(aborted.rec, 'an abort')

            local inside = load()
            inside.tick()
            inside.starter.pos = { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z + boundaryRadius - 0.1, [3] = 0 }
            inside.tick(3)
            assert(#opsTagged(inside.rec, 'finished') == 0, 'the duty holds inside the boundary')
            inside.starter.pos = { [0] = fieldPost.x + boundaryRadius + 0.1, [1] = fieldPost.y, [2] = fieldPost.z, [3] = 0 }
            inside.tick()
            assertFailEject(inside.rec, 'leaving the boundary')

            local replaced = load()
            replaced.tick(3)
            replaced.questRun.valid = false
            replaced.tick()
            assertFailEject(replaced.rec, 'a replaced run')

            local ko = load()
            ko.tick(2)
            ko.starter.dead = true
            ko.tick(3)
            assert(#opsTagged(ko.rec, 'eject') == 0 and #opsTagged(ko.rec, 'finished') == 1 and
                unboundCount(ko.rec) == 1, 'a knockout releases the duty in place')
        end)
    end)
end)
