-----------------------------------
-- Spec: Twin Adder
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
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/data/company_field_posts.lua')

describe('Why Did It Have to Be Snakes walkthrough', function()
    local questId = bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES
    local prerequisite = bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS
    local milestone = 'Quest[' .. questId .. ']Milestone:completion:event'

    local function start(level, completed)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.ADDERS_NEST,
                mainSkill = 3,
                level = level,
                completed = completed,
                gmLevel = 3,
            })
        p.fulke = p.app:scriptActorId(bahamut.zone.ADDERS_NEST, 'Serpent_Fulke')
        assert(p.fulke ~= 0, 'the production Fulke spawn must exist')
        return p
    end

    local sealItem = 1000202
    local unranked = 'Company 0; ranks: Maelstrom 0, Adder 0, Flames 0.'
    local recruit = 'Company 0; ranks: Maelstrom 0, Adder 127, Flames 0.'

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
        return p:trigger(p.fulke, 'talkDefault', 'talk'):expectSucceeded()
    end

    it('declares the phase zero reward flag and Fulke journal marker', function()
        local quest = bahamut.test.msq.loadFixtureScript(
            'scripts/quests/grand_company/twin_adder/02_Why_Did_It_Have_to_Be_Snakes.lua')
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE)
        assert(quest.phases[0].enpcs[1].icon == bahamut.questIcon.PLATE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.whyDidItHaveToBeSnakes.FULKE)
        assert(bahamut.journalMarker.whyDidItHaveToBeSnakes.FULKE == 11160003)
        assert(quest.offers[1][bahamut.zone.ADDERS_NEST].Serpent_Fulke.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        assert(quest.rewards['completion:event'].exp == 1100)
        assert(quest.rewards['completion:event'].seal_company == 2)
        assert(quest.rewards['completion:event'].seal_amount == 250)
    end)

    -- Fulke offers Breaking the Seals first.
    it('does not offer without Breaking the Seals', function()
        local p = start(22, {})
        talk(p):expectNoDelegatedEvent('processEventFulkeStart')
            :expectDelegatedEvent('processEventStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 22', function()
        local p = start(21, { prerequisite })
        talk(p):expectNoDelegatedEvent('processEventFulkeStart')
            :expectEventFn('eventTalkExclusive')
        p:assertNoQuest(questId)
    end)

    it('inducts the recruit and completes in one talk', function()
        local p = start(22, { prerequisite })
        assert(standing(p) == unranked)
        talk(p):expectDelegatedEvent('processEventFulkeStart'):assertNoQuest(questId)
        -- The quest completes only after End resumes.
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEventFulkeEnd')
            :assertHasQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(standing(p) == recruit, 'acceptance must leave a recruit, not an enlisted member')
        -- Completion clears the quest's CharVars; native coverage checks the recorded milestone and rewards.
        assert(p.player:getCharVar(milestone) == 0)
        talk(p):expectNoDelegatedEvent('processEventFulkeStart'):expectEventFn('eventTalkExclusive')
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('leaves no quest when Start answers ' .. answer, function()
            local p = start(22, { prerequisite })
            talk(p):expectDelegatedEvent('processEventFulkeStart')
            p:advanceEvent(answer):expectSucceeded():expectEnd()
                :expectNoDelegatedEvent('processEventFulkeEnd'):assertNoQuest(questId)
            assert(p.player:getCharVar(milestone) == 0)
        end)
    end

    it('retains a refused reward and retries without a second Start', function()
        local p = start(22, { prerequisite })
        chat(p, '!addcurrency ' .. sealItem .. ' 9800')
        talk(p):expectDelegatedEvent('processEventFulkeStart')
        p:advanceEvent(1):expectSucceeded():expectEnd()
            :expectNoDelegatedEvent('processEventFulkeEnd')
            :assertHasQuest(questId):assertPhase(questId, 0)
            :assertQuestEnpc(questId, bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, bahamut.questIcon.PLATE)
            :expectQuestGraphic(p.fulke, bahamut.questGraphic.COMPLETE)
        assert(p.player:getCharVar(milestone) == 0, 'refusal must not mark the reward as paid')
        assert(standing(p) == recruit, 'a refused reward must not undo induction')
        talk(p):expectEnd():expectNoDelegatedEvent('processEventFulkeStart')
            :expectNoDelegatedEvent('processEventFulkeEnd'):assertHasQuest(questId)
        chat(p, '!delcurrency ' .. sealItem .. ' 300')
        talk(p):expectNoDelegatedEvent('processEventFulkeStart')
            :expectDelegatedEvent('processEventFulkeEnd'):assertHasQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        talk(p):expectNoDelegatedEvent('processEventFulkeStart')
            :expectNoDelegatedEvent('processEventFulkeEnd'):expectEventFn('eventTalkExclusive')
    end)

    it('keeps the officer menu when no quest owns the talk', function()
        local p = start(22, { prerequisite, questId })
        talk(p):expectEventFn('eventTalkExclusive')
            :expectNoDelegatedEvent('processEventFulkeStart')
        p:advanceEvent():expectSucceeded():expectEventFn('eventTalkStepBreak')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
    end)
end)

describe('Breaking the Seals walkthrough', function()
    local questId = bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS
    local snakesQuestId = bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES
    local questPath = 'scripts/quests/grand_company/twin_adder/01_Breaking_the_Seals.lua'
    local contentPath = 'scripts/instances/quests/South_Shroud/Breaking_the_Seals.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0g101'
    local contentName = 'SimpleContentCom0g101'
    local contentAreaType = 1
    local winSignal = 'com0g1FamiliarDefeated'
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

    -- Com0g1_Drake_Familiar in the first instance slot: content member 0x40000 + spawn id % 1000.
    local familiarActorId = 1073741824 + (bahamut.zone.SOUTH_SHROUD * 524288) + 0x40000 +
        (bahamut.battleNpcSpawn.SOUTH_SHROUD.DRAKE_FAMILIAR_1 % 1000)

    local function enterTrial()
        local p = start(bahamut.zone.SOUTH_SHROUD, 10)
        pushOn(p, bahamut.zone.SOUTH_SHROUD, 'Com0g1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEventUrianger')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPrivateArea(contentName, contentAreaType)
        -- The trial has no curated spawn data; the familiar's catalog row spawns it at zone-in.
        local spawned = false
        for index = 1, #p.last.zoneInClientSends do
            local packet = p.last.zoneInClientSends[index]
            spawned = spawned or (packet.opcode == 0x00CA and packet.sourceId == familiarActorId)
        end

        assert(spawned, 'the zone-in must spawn Com0g1_Drake_Familiar with 0x00CA')
        return p
    end

    it('declares the native reward, the Oath handoff, the trial and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1541 and reward.gil == nil and reward.seal_amount == nil)
        assert(#reward.consume == 1 and reward.consume[1].itemId == bahamut.item.AILITHS_OATH and
            reward.consume[1].quantity == 1 and reward.consume[1].package == bahamut.inventoryLocation.KEYITEMS)
        assert(quest.offers[1][bahamut.zone.ADDERS_NEST].Serpent_Fulke.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.breakingTheSeals.AILITH)
        assert(quest.phases[1].markers[1] == bahamut.journalMarker.breakingTheSeals.URIANGER)
        local trigger = quest.phases[1].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == 'Com0g1_Urianger_Trigger')
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(quest.phases[2].markers[1] == bahamut.journalMarker.breakingTheSeals.AILITH)
        assert(quest.phases[3].markers[1] == 11160003)
        assert(quest.phases[3].enpcs[1].icon == bahamut.questIcon.PLATE)
        local area = quest.contentAreas.familiar
        assert(area.content == contentName and area.actor == 'Com0g101' and
            area.contentZoneId == bahamut.zone.SOUTH_SHROUD and area.maxPartySize == 3)
        assert(bahamut.instance.lookup[contentName] == 'South_Shroud/Breaking_the_Seals')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer below level 22', function()
        local p = start(bahamut.zone.ADDERS_NEST, nil, 21)
        talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke')
            :expectNoDelegatedEvent('processEventStart'):expectEventFn('eventTalkExclusive')
        p:assertNoQuest(questId)
    end)

    it('does not offer to a member of another company', function()
        local p = start(bahamut.zone.ADDERS_NEST, nil)
        chat(p, '!setgc 1 11')
        talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke'):expectNoDelegatedEvent('processEventStart')
        p:assertNoQuest(questId)
    end)

    it('accepts at Fulke into Prog 0 at journal 0', function()
        local p = start(bahamut.zone.ADDERS_NEST, nil)
        talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke'):expectDelegatedEvent('processEventStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 0, 'acceptance holds Prog 0, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(questId, bahamut.enpcClass.AILITH, bahamut.questIcon.MAP)
    end)

    it('leaves no quest when Start is declined', function()
        local p = start(bahamut.zone.ADDERS_NEST, nil)
        talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke'):expectDelegatedEvent('processEventStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    for _, prog in ipairs({ 0, 10, 20 }) do
        it('repeats Fulke\'s reminder at Prog ' .. prog, function()
            local p = start(bahamut.zone.ADDERS_NEST, prog)
            talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke')
                :expectDelegatedEvent('processEventStartAfter'):expectNoDelegatedEvent('processEventClear')
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == prog, 'the reminder holds the Prog, got ' .. tostring(progOf(p)))
        end)
    end

    it('repeats Ailith\'s reminder at Prog 10', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 10)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilithShirenFree')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    it('sends the recruit from Ailith to Urianger', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 0)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilithShiren')
            :expectNoDelegatedEvent('defaultTalkWithAilith_001')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10, 'the briefing moves the Prog to 10, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, 'Com0g1_Urianger_Trigger')
    end)

    it('does not arm or route the trigger outside Prog 10', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 20)
        p:assertPhase(questId, 2)
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Com0g1_Urianger_Trigger')
        p:trigger(actorIn(p, bahamut.zone.SOUTH_SHROUD, 'Com0g1_Urianger_Trigger'), 'pushDefault', 'push')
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
        local p = start(bahamut.zone.SOUTH_SHROUD, nil)
        local directorId = p:seedDirector(directorPath)
        p:trigger(directorId, 'noticeEvent', 5)
            :expectSucceeded()
            :expectEnd()
            :expectNoDelegatedEvent('questBaseRewardSeting')
        p:assertNoQuest(questId)
    end)

    -- The run finds its owner through the live player and area handles, not the mocks.
    it('binds the duty for its owner on the first content tick', function()
        local p = enterTrial()
        -- The content tick waits for the zone-in to complete.
        p.player:completeZoneIn()
        p:tickContentUpdate():drain()
        assert(gameMessageCount(p, bahamut.gameMessage.BOUND_BY_DUTY) == 1, 'the owner in the trial hears the bind line')
    end)

    it('stays in the open forest when the join ask is declined', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 10)
        pushOn(p, bahamut.zone.SOUTH_SHROUD, 'Com0g1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded():expectNoDelegatedEvent('processEventUrianger')
        p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea()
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
            :expectDelegatedEvent('processEventUriangerMore')
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1, 'the win toasts the objectives once')
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)
        assert(gameMessageIndex(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) <
            gameMessageIndex(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE), 'the unbind line precedes the toast')

        p:assertPhase(questId, 2)
        assert(progOf(p) == 20, 'the win moves the Prog to 20, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.AILITH, bahamut.questIcon.MAP)
        -- The return lands on the trigger, which Prog 20 no longer arms.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Com0g1_Urianger_Trigger')
    end)

    -- Abandoning and re-adding during the entry scene must not send the replacement in.
    it('keeps a run replaced during the trial entry scene out of the trial', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 10)
        pushOn(p, bahamut.zone.SOUTH_SHROUD, 'Com0g1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEventUrianger')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea()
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
        p:trigger(directorId, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('processEventUriangerMore')

        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 10)
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        assert(progOf(p) == 10, 'the replacement keeps Prog 10, got ' .. tostring(progOf(p)))
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0, 'the old run must not toast')
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 0, 'the old run must not unbind')
    end)

    -- A familiar killed in the open world is not the trial's: nothing waits on its signal.
    it('ignores a win signal raised outside the trial', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 10)
        p:driveSignal(winSignal)
        p:assertPhase(questId, 1):assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea()
        assert(progOf(p) == 10, 'a stray signal holds Prog 10, got ' .. tostring(progOf(p)))
    end)

    it('issues the Oath at Ailith once and moves to Prog 30', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 20)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilith')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the Oath should be announced once')
        p:assertPhase(questId, 3)
        assert(progOf(p) == 30, 'the Oath moves the Prog to 30, got ' .. tostring(progOf(p)))

        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilithFree')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held Oath is not issued again')
    end)

    -- Abandoning keeps the Oath, so a later run can reach Ailith already holding it.
    it('advances at Ailith without a second Oath when one is already held', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 20)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilith')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 30)

        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 20)
        -- A fresh run has no recorded milestone.
        p.player:seedCharVar('Quest[' .. questId .. ']Milestone:oath:granted', 0)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilith')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held Oath is not issued again')
        assert(progOf(p) == 30, 'a held Oath still moves the Prog to 30, got ' .. tostring(progOf(p)))
    end)

    -- Abandonment keeps key items natively, so the re-added run finds the Oath held.
    it('keeps the Oath across an abandon and advances without reissuing it', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 20)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilith')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the Oath should be announced once')
        assert(progOf(p) == 30)

        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 20)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilith')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'the held Oath is not issued again')
        assert(progOf(p) == 30, 'the held Oath still moves the Prog to 30, got ' .. tostring(progOf(p)))
    end)

    -- Closing a scene whose run was abandoned and re-added must leave the new run alone.
    it('leaves a run replaced during the Oath scene at Prog 0', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 20)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilith')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p:assertHasQuest(questId)
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'the replaced run must not issue the Oath')
        assert(progOf(p) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p)))
        p:assertPhase(questId, 0)

        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilithShiren')
    end)

    it('reissues a missing Oath at Prog 30', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 30)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilithFree')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'a missing Oath should be reissued')
        assert(progOf(p) == 30)
    end)

    it('refuses the report at Fulke without the Oath', function()
        local p = start(bahamut.zone.ADDERS_NEST, 30)
        talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke')
            :expectDelegatedEvent('processEventStartAfter'):expectNoDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(questId)
        assert(progOf(p) == 30)
    end)

    -- Native coverage checks the Oath removal and the stored EXP; this case
    -- checks the one settled reply and the hand-off to the next quest.
    it('settles at Fulke with the Oath and opens Why Did It Have to Be Snakes', function()
        local p = start(bahamut.zone.SOUTH_SHROUD, 20)
        talkTo(p, bahamut.zone.SOUTH_SHROUD, 'Gc_1001628'):expectDelegatedEvent('processEventAilith')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 30)

        assert(p.player:gotoZone(bahamut.zone.ADDERS_NEST))
        talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke'):expectDelegatedEvent('processEventClear')
        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(questId)
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        assert(expEarnedCount(p) == 1, 'the EXP grant must send one earned line')

        talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke'):expectDelegatedEvent('processEventFulkeStart')
        p:assertNoQuest(snakesQuestId)
    end)

    describe('content script', function()
        local starterId = 0x100
        local familiarId = 0x4F000001
        local masterId = 0x5FF80001
        local contentName = 'SimpleContentCom0g101'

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

        it('spawns and rosters the familiar, then binds and engages', function()
            local w = load()
            assert(#w.rec.spawns == 1 and w.rec.spawns[1] == bahamut.battleNpcSpawn.SOUTH_SHROUD.DRAKE_FAMILIAR_1)
            assert(#w.rec.members == 3 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director and
                w.rec.members[3] == w.familiar)
            assert(#opsTagged(w.rec, 'group') == 1)
            assert(opsTagged(w.rec, 'state')[1].state == bahamut.actorState.ACTIVE)

            w.tick(2)
            local messages = opsTagged(w.rec, 'msg')
            assert(#messages == 3 and messages[1].id == bahamut.gameMessage.BOUND_BY_DUTY and
                messages[2].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[2].param == bahamut.displayName.DRAKE_FAMILIAR and messages[2].count == 1 and
                messages[3].id == bahamut.gameMessage.TIME_REMAINING and messages[3].param == 30)
            assert(#opsTagged(w.rec, 'engage') == 0, 'the familiar holds before the engage delay')

            w.tick(5)
            local engages = opsTagged(w.rec, 'engage')
            assert(#engages == 1 and engages[1].actor == familiarId and engages[1].target == starterId)
            messages = opsTagged(w.rec, 'msg')
            assert(#messages == 4, 'the entry lines are sent once, then the engage line')
            assert(messages[4].id == bahamut.gameMessage.MOB_ENGAGED and messages[4].localized == true and
                messages[4].param == bahamut.displayName.DRAKE_FAMILIAR, 'the engage line names the familiar')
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
            assert(#opsTagged(w.rec, 'phase') == 0, 'the reminders run out before the limit')
        end)

        it('raises the win after the settle delay and repeats it', function()
            local w = load()
            w.tick(3)
            w.area.mobs = {}
            w.tick(2)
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
            w.tick(3)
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
            assert(eject.x == 1195.693 and eject.z == 1090.484)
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
            w.tick(3, second)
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

describe('Serenity, Purity, Sanctity official enlistment walkthrough', function()
    local questId = bahamut.quest.grandCompany.twinAdder.SERENITY_PURITY_SANCTITY
    local startEvent = 'processEventFulkeStart'
    local finishEvent = 'processEventFulkeEnd'
    local enlisted = 'Company 2; ranks: Maelstrom 0, Adder 11, Flames 0.'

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
                zoneId = bahamut.zone.ADDERS_NEST,
                mainSkill = classId or 3,
                level = level or 25,
                completed = prerequisites(excluded),
                -- Quest 05 shares the officer's start event; hold it incomplete to isolate enlistment.
                quests = excluded == 111605 and { { id = excluded, phase = 1 } } or {},
                gmLevel = 3,
            })
        if excluded == 111605 then
            p.player:seedCharVar('Quest[' .. excluded .. ']Prog', 20)
            p:assertHasQuest(excluded):assertPhase(excluded, 1)
        end

        p.officer = p.app:scriptActorId(bahamut.zone.ADDERS_NEST, 'Serpent_Fulke')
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

    for _, missing in ipairs({ 111405, 111605, 111805, 111606 }) do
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

describe('Adder\'s Nest Egg walkthrough', function()
    local questId = bahamut.quest.grandCompany.twinAdder.ADDERS_NEST_EGG
    local prerequisite = bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES
    local milestone = 'Quest[' .. questId .. ']Milestone:completion:event'
    local startEvent = 'processEventStart'

    local function start(level, completed)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.ADDERS_NEST,
                mainSkill = 3,
                level = level,
                completed = completed,
                gmLevel = 3,
            })
        p.officer = p.app:scriptActorId(bahamut.zone.ADDERS_NEST, 'Serpent_Haurtelle')
        assert(p.officer ~= 0, 'the production Haurtelle spawn must exist')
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
        return p:trigger(p.officer, 'talkDefault', 'talk'):expectSucceeded()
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

    it('declares a seal-less EXP reward and the Haurtelle offer', function()
        local quest = bahamut.test.msq.loadFixtureScript(
            'scripts/quests/grand_company/twin_adder/03_Adders_Nest_Egg.lua')
        assert(quest.settlement == 'native')
        assert(quest.rewards['completion:event'].exp == 1100)
        assert(quest.rewards['completion:event'].seal_company == nil)
        assert(quest.rewards['completion:event'].seal_amount == nil)
        assert(quest.rewards['completion:event'].items == nil)
        assert(quest.phases == nil, 'the quest declares no journal marker or ENpc overlay')
        assert(quest.offers[1][bahamut.zone.ADDERS_NEST].Serpent_Haurtelle.onSpawnGraphic ==
            bahamut.questGraphic.AVAILABLE)
    end)

    -- Each case starts its own walkthrough player in its own test.
    for _, case in ipairs(
        {
            { name = 'without Why Did It Have to Be Snakes', level = 22, completed = {} },
            { name = 'below level 22',                       level = 21, completed = { prerequisite } },
        }) do
        it('does not offer ' .. case.name, function()
            local p = start(case.level, case.completed)
            talk(p):expectNoDelegatedEvent(startEvent)
            p:assertNoQuest(questId)
        end)
    end

    it('does not offer the quest to a member of another company', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 3 11')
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

    it('offers the quest to a Twin Adder member ahead of the shop', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 2 11')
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

    it('retries an accepted run after Start is interrupted', function()
        local p = start(22, { prerequisite })
        chat(p, '!quest add ' .. questId)
        talk(p):expectDelegatedEvent(startEvent):assertHasQuest(questId)
        -- Administrative release ends the scene and drops its parked coroutine.
        chat(p, '!release')
        p:expectEnd():assertHasQuest(questId)
        assert(sendCount(p, 0x0139, 0x2E, EXP_EARNED) == 0, 'interruption must not pay')
        assert(p.player:getCharVar(milestone) == 0)
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
        talk(p):expectNoDelegatedEvent(startEvent)
        assert(sendCount(p, 0x0139, 0x2E, EXP_EARNED) == 0, 'duplicate talk must not pay')
        assert(sendCount(p, nil, 0x04, QUEST_COMPLETE) == 0, 'duplicate talk must not complete again')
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
        -- Why Did It Have to Be Snakes is not complete, so the quest is not offered.
        local p = start(22, {})
        chat(p, '!setgc 2 11')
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

    it('shows the offer icon on a streamed Haurtelle and clears it once the quest settles', function()
        local p = start(22, { prerequisite })
        p.player:seedStreamedActor(p.officer)
        -- Settlement queues a spawn-hook refresh, which this send list carries.
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        p:expectQuestGraphic(p.officer, bahamut.questGraphic.NONE)
    end)

    it('returns a Twin Adder member to the shop after the quest completes', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 2 11')
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        talk(p):expectEventFn('eventTalkPreJoin'):expectNoDelegatedEvent(startEvent)
    end)
end)

describe('The Mail Must Get Through walkthrough', function()
    local questId = bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH
    local questPath = 'scripts/quests/grand_company/twin_adder/04_The_Mail_Must_Get_Through.lua'
    local contentPath = 'scripts/instances/quests/North_Shroud/The_Mail_Must_Get_Through.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0g401'
    local progName = 'Quest[' .. questId .. ']Prog'
    local milestoneName = 'Quest[' .. questId .. ']Milestone:completion:event'
    local entryName = 'Com0g4_Battle_Entry'
    local fieldPost = { x = -636.610, y = 18.129, z = -2031.650 }
    local failEject = { x = -636.610, y = 20.557, z = -2019.650, rot = 3.142 }
    local journalByProg = { [10] = 0, [20] = 1, [30] = 2, [40] = 3 }
    local sealItem = 1000202
    local OBTAIN_ITEM = 25246
    -- The engine projects every journal write as this line.
    local JOURNAL_UPDATED = 25116
    local bestiarius = bahamut.displayName.IMPERIAL_BESTIARIUS_3280017
    local triarius = bahamut.displayName.IMPERIAL_TRIARIUS_3280019
    local veles = bahamut.displayName.IMPERIAL_VELES_3280022
    -- Production wave members 100..104 in the first instance slot.
    local waveBase = 1073741824 + bahamut.zone.NORTH_SHROUD * 524288 + 0x40000 + 100
    local waveMembers = { { 0, 1 }, { 2, 3 }, { 4 } }

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    local function start(level, withoutPrerequisite, prog)
        local completed =
        {
            bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS,
            bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES,
        }
        if not withoutPrerequisite then
            completed[#completed + 1] = bahamut.quest.grandCompany.twinAdder.ADDERS_NEST_EGG
        end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.ADDERS_NEST,
                mainSkill = 3,
                level = level or 22,
                completed = completed,
                quests = prog ~= nil and { { id = questId, phase = journalByProg[prog] } } or nil,
                gmLevel = 3,
            })
        chat(p, '!setgc 2 127')
        chat(p, '!setgc 0 0')
        if prog ~= nil then
            p.player:seedCharVar(progName, prog)
        end

        return p
    end

    local function talkTo(p, zone, name)
        local actorId = p.app:scriptActorId(zone, name)
        assert(actorId ~= 0, name .. ' must have a production spawn')
        return p:trigger(actorId, 'talkDefault', 'talk'):expectSucceeded()
    end

    local function moveTo(p, zone, x, y, z)
        assert(p.player:gotoZone(zone, x or 0.000, y or 0.000, z or 0.000))
        p.player:completeZoneIn()
    end

    local function officer(p)
        return talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke')
    end

    local function accept(p)
        officer(p):expectDelegatedEvent('processEventStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 10)
    end

    local function pushEntry(p)
        moveTo(p, bahamut.zone.NORTH_SHROUD, fieldPost.x, fieldPost.y, fieldPost.z)
        local entry = p.app:scriptActorId(bahamut.zone.NORTH_SHROUD, entryName)
        assert(entry ~= 0, 'the field entry must be a production actor')
        return p:trigger(entry, 'pushDefault', 'push')
    end

    local function enterBattle(p)
        pushEntry(p):expectSucceeded():expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():assertPrivateArea('SimpleContentCom0g401', 1)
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

    local function winBattle(p)
        enterBattle(p)
        clearWaves(p)
        p:assertPublicArea():assertPhase(questId, 1)
        assert(p.player:getCharVar(progName) == 20, 'only the cleared private waves earn the battle receipt')
        p.player:completeZoneIn()
        p:assertQuestEnpc(questId, bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, bahamut.questIcon.MAP)
    end

    local function readyToFinish()
        local p = start()
        accept(p)
        winBattle(p)
        moveTo(p, bahamut.zone.ADDERS_NEST)
        officer(p):expectDelegatedEvent('processEventFulke')
        p:advanceEvent():expectSucceeded():assertPhase(questId, 2)
        assert(p.player:getCharVar(progName) == 30)
        p:assertQuestEnpc(questId, bahamut.enpcClass.RADULF, bahamut.questIcon.MAP)
        moveTo(p, bahamut.zone.EASTERN_THANALAN, 1131.960, 251.290, 207.868)
        talkTo(p, bahamut.zone.EASTERN_THANALAN, 'Radulf'):expectDelegatedEvent('processEventRadulf')
        p:advanceEvent():expectSucceeded():assertPhase(questId, 3)
        assert(p.player:getCharVar(progName) == 40)
        p:assertQuestEnpc(questId, bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, bahamut.questIcon.PLATE)
        moveTo(p, bahamut.zone.ADDERS_NEST)
        return p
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

    local function finish(p)
        officer(p):expectDelegatedEvent('processEventClear')
        local args = delegatedNumbers(p, 'processEventClear')
        assert(#args == 2 and args[1] == 0 and args[2] == 0, 'Clear must carry the com0g410 cutscene pair 0, 0')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
            :expectQuestGraphic(p.app:scriptActorId(bahamut.zone.ADDERS_NEST, 'Serpent_Fulke'),
                bahamut.questGraphic.NONE)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'settlement must grant EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'settlement must complete once')
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 1, 'settlement must award the Serpent Seals once')
    end

    it('declares native EXP, 500 Serpent Seals, consumption and a party field battle', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1541)
        assert(reward.seal_company == bahamut.grandCompany.TWIN_ADDER and reward.seal_amount == 500)
        assert(reward.consume[1].itemId == bahamut.item.MAGITEK_DESIGNS)
        assert(reward.consume[1].package == bahamut.inventoryLocation.KEYITEMS)
        assert(quest.contentAreas.field.maxPartySize == 3)
        assert(quest.contentAreas.field.actor == 'Com0g401')
        assert(bahamut.instance.lookup.SimpleContentCom0g401 == 'North_Shroud/The_Mail_Must_Get_Through')
        local trigger = quest.phases[0].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == entryName)
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.theMailMustGetThrough.BATTLE_ENTRY)
        assert(next(quest.phases[4]) == nil and quest.phases[5] == nil, 'completion lands on journal phase 4')
    end)

    it('refuses the offer without Adders Nest Egg', function()
        local p = start(22, true)
        officer(p):expectNoDelegatedEvent('processEventStart'):assertNoQuest(questId)
    end)

    it('refuses the offer below level 22', function()
        local p = start(21)
        officer(p):expectNoDelegatedEvent('processEventStart'):assertNoQuest(questId)
    end)

    it('refuses the offer for another company', function()
        local p = start()
        chat(p, '!setgc 3 11')
        officer(p):expectNoDelegatedEvent('processEventStart'):assertNoQuest(questId)
    end)

    -- It Kills with Fire offers on the same officer to an enlisted level-30 member.
    it('offers The Mail Must Get Through over It Kills with Fire to an enlisted member', function()
        local p = start(30)
        chat(p, '!setgc 2 11')
        accept(p)
        p:assertNoQuest(bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA)
    end)

    it('arms the hidden field trigger at Prog 10 on journal phase 0', function()
        local p = start()
        accept(p)
        p:assertPhase(questId, 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
    end)

    it('does not arm or route the trigger outside Prog 10', function()
        local p = start(22, false, 20)
        p:assertPhase(questId, 1)
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, entryName)
        pushEntry(p):expectNoDelegatedEvent('contentsJoinAskInBasaClass')
        p:assertPublicArea()
        assert(p.player:getCharVar(progName) == 20)
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('stays in the open field when the join ask answers ' .. answer, function()
            local p = start()
            accept(p)
            pushEntry(p):expectSucceeded():expectDelegatedEvent('contentsJoinAskInBasaClass')
            p:advanceEvent(answer):expectSucceeded():expectNoDelegatedEvent('questBaseRewardSeting')
            p:assertZone(bahamut.zone.NORTH_SHROUD):assertPublicArea()
            assert(p:findDirector(directorPath) == 0, 'a declined ask must not create the director')
            assert(p.player:getCharVar(progName) == 10)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        end)
    end

    -- The harness drives one character, so the party refusals are driven on the
    -- fixture's section handler with a mock that reports the refusal code.
    for _, case in ipairs(
        {
            { code = 'partyTooLarge',  text = 'Your party is too large to enter this duty together.' },
            { code = 'memberNotReady', text = 'A party member is not ready to enter this duty.' },
        }) do
        it('refuses ' .. case.code .. ' at the entry before the join ask', function()
            local quest = bahamut.test.msq.loadFixtureScript(questPath)
            local entry = quest.sections[2][bahamut.zone.NORTH_SHROUD][entryName]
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
                endEvent = function() ended = ended + 1 end,
                runEventFunction = function(_, name)
                    error('a refused party must not reach ' .. tostring(name))
                end,
            }
            entry.onPush(player, {}, {})
            assert(#sent == 1 and sent[1].messageType == bahamut.messageType.SYSTEM and sent[1].text == case.text,
                'the refusal prints its system line once')
            assert(ended == 1, 'the refusal ends the push event once')
        end)
    end

    it('completes the full production offer, waves, letter and designs route', function()
        finish(readyToFinish())
    end)

    it('prints the retail duty lines in order across the three waves', function()
        local p = start()
        accept(p)
        enterBattle(p)

        -- No engage or group-defeated line on any tick of the run.
        local function tick(step)
            p:tickContentUpdate():drain()
            local lines = dutyLines(p)
            for _, textId in ipairs({ bahamut.gameMessage.MOB_GROUP_ENGAGED, bahamut.gameMessage.MOB_ENGAGED, bahamut.gameMessage.MOB_GROUP_DEFEATED }) do
                assert(lineCount(lines, textId) == 0, step .. ': text ' .. textId .. ' must not be sent')
            end
        end

        tick('entry')
        local lines = expectDutyLines(p,
            {
                { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP },
                { bahamut.gameMessage.BOUND_BY_DUTY },
            }, 'entry')
        assert(lineCount(lines, bahamut.gameMessage.TIME_REMAINING) == 0, 'the timer line trails the objective')
        for _ = 2, 6 do
            tick('before the timer')
            assert(lineCount(dutyLines(p), bahamut.gameMessage.TIME_REMAINING) == 0, 'no timer line before 6 s')
        end

        tick('timer')
        expectDutyLines(p, { { bahamut.gameMessage.TIME_REMAINING } }, 'timer')

        killWave(p, waveMembers[1])
        tick('wave 1 cleared')
        expectDutyLines(p, { { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP } }, 'wave 1 cleared')
        tick('wave 2')
        assert(lineCount(dutyLines(p), bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP) == 0, 'wave 2 objective is sent once')

        killWave(p, waveMembers[2])
        tick('wave 2 cleared')
        expectDutyLines(p, { { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP } }, 'wave 2 cleared')
        tick('wave 3')
        assert(lineCount(dutyLines(p), bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP) == 0, 'wave 3 objective is sent once')

        killWave(p, waveMembers[3])
        tick('win')
        lines = expectDutyLines(p,
            {
                { bahamut.gameMessage.OBTAIN_KEY_ITEM },
                { bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE },
                { JOURNAL_UPDATED },
                { bahamut.gameMessage.UNBOUND_FROM_DUTY },
            }, 'win')
        assert(lineCount(lines, bahamut.gameMessage.MOB_DEFEATED) == 0, 'the last wave goes straight to the letter')
        p:assertPublicArea():assertPhase(questId, 1)
        assert(p.player:getCharVar(progName) == 20)
    end)

    it('refuses the report at a full seal wallet before the Clear scene', function()
        local p = readyToFinish()
        chat(p, '!addcurrency ' .. sealItem .. ' 9600')
        officer(p):expectEnd():expectNoDelegatedEvent('processEventClear'):assertHasQuest(questId)
            :assertQuestEnpc(questId, bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, bahamut.questIcon.PLATE)
        assert(p.player:getCharVar(progName) == 40, 'a refused wallet keeps the report open')
        assert(p.player:getCharVar(milestoneName) == 0, 'a refused wallet must not mark the reward as paid')
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        chat(p, '!delcurrency ' .. sealItem .. ' 200')
        finish(p)
    end)

    it('grants only once on duplicate officer talk', function()
        local p = readyToFinish()
        finish(p)
        officer(p):expectNoDelegatedEvent('processEventClear'):assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 0)
    end)

    it('retries an interrupted Clear scene without replaying the battle', function()
        local p = readyToFinish()
        officer(p):expectDelegatedEvent('processEventClear')
        chat(p, '!release')
        p:assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 40)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    it('does not settle a run replaced during Clear', function()
        local p = readyToFinish()
        officer(p):expectDelegatedEvent('processEventClear')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 40)
        p:advanceEvent():expectSucceeded():assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 40, 'the replacement at the same step must not settle')
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 0)
    end)

    it('retries an interrupted field join prompt', function()
        local p = start()
        accept(p)
        pushEntry(p):expectSucceeded():expectDelegatedEvent('contentsJoinAskInBasaClass')
        chat(p, '!release')
        p:assertPublicArea()
        assert(p.player:getCharVar(progName) == 10)
        enterBattle(p)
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
        p:tickContentUpdate():drain():assertHasQuest(questId):assertPublicArea()
        assert(p.player:getCharVar(progName) == 10, 'the replacement at the same step must not inherit the old victory')
        assert(p.player:getCharVar('Quest[' .. questId .. ']Milestone:battle:won') == 0)
    end)

    describe('content script', function()
        local starterId = 0x100
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001
        local contentName = 'SimpleContentCom0g401'
        local spawnIds = bahamut.battleNpcSpawn.NORTH_SHROUD

        -- One module load per case; the mocks record every send, grant, warp and transition.
        local function load(letterRefused)
            local rec = { ops = {}, spawns = {} }
            local hp = {}
            local area

            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local mob = { actorId = mobBase + #rec.spawns - 1 }
                mob.changeState = function() end
                hp[mob.actorId] = 1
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
                                    return not letterRefused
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
                }
                return 'applied'
            end
            questRun.updateENpcs = function() end

            local starter =
            {
                actorId = starterId,
                dead = false,
                prog = 10,
                pos = { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z },
            }
            starter.isDead = function(self) return self.dead end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getQuest = function() return questRun end
            starter.getCharVar = function(self) return self.prog end
            starter.getPos = function(self) return self.pos end
            starter.getActorInInstance = function(_, actorId)
                local value = hp[actorId]
                return value ~= nil and { getHP = function() return value end } or nil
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

            local function kill(actorId)
                hp[actorId] = 0
                for index, mob in ipairs(area.mobs) do
                    if mob.actorId == actorId then
                        table.remove(area.mobs, index)
                        break
                    end
                end
            end

            return
            {
                rec = rec,
                area = area,
                starter = starter,
                content = content,
                questRun = questRun,
                kill = kill,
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

        local function clearAllWaves(w)
            w.tick()
            w.kill(mobBase)
            w.kill(mobBase + 1)
            w.tick(2)
            w.kill(mobBase + 2)
            w.kill(mobBase + 3)
            w.tick(2)
            w.kill(mobBase + 4)
        end

        it('prints the duty lines in retail order across the three waves', function()
            local w = load()
            assert(#w.rec.spawns == 2 and w.rec.spawns[1] == spawnIds.IMPERIAL_FUNDITOR_1 and
                w.rec.spawns[2] == spawnIds.IMPERIAL_BESTIARIUS_1)

            w.tick()
            local seen = expectLines(w.rec, 0,
                {
                    { tag = 'msg', id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = bestiarius, count = 2 },
                    { tag = 'msg', id = bahamut.gameMessage.BOUND_BY_DUTY },
                }, 'entry')
            assert(#opsTagged(w.rec, 'engage') == 2, 'both wave 1 members engage the owner')
            w.tick(5)
            seen = expectLines(w.rec, seen, {}, 'the timer line waits 6 s')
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
            seen = expectLines(w.rec, seen, {}, 'wave 2 engages quietly')
            assert(#opsTagged(w.rec, 'engage') == 4, 'both wave 2 members engage the owner')

            w.kill(mobBase + 2)
            w.kill(mobBase + 3)
            w.tick()
            seen = expectLines(w.rec, seen,
                { { tag = 'msg', id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = veles, count = 1 } }, 'wave 2 cleared')
            assert(#w.rec.spawns == 5 and w.rec.spawns[5] == spawnIds.IMPERIAL_VELES_1)
            w.tick()
            seen = expectLines(w.rec, seen, {}, 'wave 3 engages quietly')
            assert(#opsTagged(w.rec, 'engage') == 5, 'the veles engages the owner')

            w.kill(mobBase + 4)
            local winFrom = #w.rec.ops + 1
            w.tick()
            expectLines(w.rec, seen,
                {
                    { tag = 'attention', id = bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, param = questId },
                    { tag = 'msg',       id = bahamut.gameMessage.UNBOUND_FROM_DUTY },
                }, 'win')
            assert(tagsFrom(w.rec, winFrom) == 'keyItem,attention,transition,unbound,finished,eject',
                'the win runs letter, toast, journal, unbind, then the return: got ' .. tagsFrom(w.rec, winFrom))
            local letters = opsTagged(w.rec, 'keyItem')
            assert(#letters == 1 and letters[1].itemId == bahamut.item.IMPERIAL_LETTER, 'the win grants the letter once')
            local transitions = opsTagged(w.rec, 'transition')
            assert(#transitions == 1 and transitions[1].from == 10 and transitions[1].to == 20 and
                transitions[1].milestone == 'battle:won' and transitions[1].phase == 1)
            local ejects = opsTagged(w.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == fieldPost.x and ejects[1].y == fieldPost.y and ejects[1].z == fieldPost.z,
                'the win leaves the player at the post')
            assert(#opsTagged(w.rec, 'finished') == 1)
            w.tick(3)
            assert(#opsTagged(w.rec, 'finished') == 1 and unboundCount(w.rec) == 1, 'a finished run stays quiet')
            -- yryB7DxHg48 2:40/3:00 shows no engage or group-defeated line.
            for _, op in ipairs(w.rec.ops) do
                assert(op.id ~= bahamut.gameMessage.MOB_GROUP_ENGAGED and op.id ~= bahamut.gameMessage.MOB_ENGAGED and
                    op.id ~= bahamut.gameMessage.MOB_GROUP_DEFEATED, 'the run never sends text ' .. tostring(op.id))
            end
        end)

        -- Fulke re-grants the letter at Prog 20, so a refused grant must not cost the fight.
        it('advances the win when the letter grant is refused', function()
            local w = load(true)
            clearAllWaves(w)
            w.tick()
            local transitions = opsTagged(w.rec, 'transition')
            assert(#opsTagged(w.rec, 'keyItem') == 1 and #transitions == 1 and transitions[1].to == 20)
            assert(#opsTagged(w.rec, 'eject') == 1 and unboundCount(w.rec) == 1)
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

        it('ejects past the push circle on timeout, abort and a replaced run, and leaves a knockout in place', function()
            local function assertFailEject(rec, step)
                local ejects = opsTagged(rec, 'eject')
                assert(#ejects == 1 and ejects[1].x == failEject.x and ejects[1].y == failEject.y and
                    ejects[1].z == failEject.z and ejects[1].rot == failEject.rot, step .. ' ejects past the entry circle once')
                assert(#opsTagged(rec, 'finished') == 1 and unboundCount(rec) == 1, step .. ' unbinds once')
                assert(#opsTagged(rec, 'transition') == 0 and #opsTagged(rec, 'keyItem') == 0, step .. ' earns nothing')
            end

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

            local replaced = load()
            clearAllWaves(replaced)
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


describe('Their Finest Hour walkthrough', function()
    local questId = bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR
    local prerequisite = bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH
    local questPath = 'scripts/quests/grand_company/twin_adder/05_Their_Finest_Hour.lua'
    local contentPath = 'scripts/instances/quests/South_Shroud/Their_Finest_Hour.lua'
    local progName = 'Quest[' .. questId .. ']Prog'
    local milestoneName = 'Quest[' .. questId .. ']Milestone:completion:event'
    local directorPath = 'Quest/QuestDirectorCom0g501'
    local ceremonyName = 'Com0g5_Ceremony'
    local entryName = 'Com0g5_Battle_Entry'
    local ceremonyPost = { x = -63.560, y = 18.130, z = -1565.320 }
    local fieldPost = { x = 1605.010, y = 0.125, z = 1275.280 }
    local exitSpot = { x = 1596.500, y = 0.069, z = 1266.800, rot = 0.787 }
    -- Owner placement for the amphitheatre landing.
    local landing = { x = -96.140, y = 11.100, z = -1628.285, rot = 1.068 }
    local gateReturn = { x = -86.980, y = 16.226, z = -1599.920, rot = -2.524 }
    local pastArea = 'PrivateAreaMasterPast'
    local amphitheatreType = 13
    local rootslakeType = 1
    local joinAsk = 'instanceAreaJoinAskInBasaClass'
    local dutyAsk = 'contentsJoinAskInBasaClass'
    local journalByProg = { [10] = 0, [20] = 1, [30] = 2, [40] = 3 }
    local sealItem = 1000202
    local OBTAIN_ITEM = 25246
    -- The engine projects every journal write as this line.
    local JOURNAL_UPDATED = 25116
    local QUEST_ACCEPTED = 25224
    -- Production members 110..113 in the first instance slot: the golem, then three tenders.
    local targetBase = 1073741824 + bahamut.zone.SOUTH_SHROUD * 524288 + 0x40000 + 110
    local winDelayTicks = 5
    local exitDelayTicks = 3

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- opts: prog, zoneId, privateArea, privateAreaType, completed.
    local function start(withoutPrerequisite, level, mainSkill, opts)
        opts = opts or {}
        local completed =
        {
            bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS,
            bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES,
            bahamut.quest.grandCompany.twinAdder.ADDERS_NEST_EGG,
        }
        if not withoutPrerequisite then completed[#completed + 1] = prerequisite end

        for _, id in ipairs(opts.completed or {}) do completed[#completed + 1] = id end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = opts.zoneId or bahamut.zone.ADDERS_NEST,
                privateArea = opts.privateArea,
                privateAreaType = opts.privateAreaType,
                mainSkill = mainSkill or 3,
                level = level or 25,
                completed = completed,
                quests = opts.prog ~= nil and { { id = questId, phase = journalByProg[opts.prog] } } or nil,
                gmLevel = 3,
            })
        chat(p, '!setgc 2 127')
        chat(p, '!setgc 0 0')
        if opts.prog ~= nil then
            p.player:seedCharVar(progName, opts.prog)
        end

        return p
    end

    local function startAt(prog, zoneId, privateArea, privateAreaType, completed)
        return start(false, nil, nil,
            { prog = prog, zoneId = zoneId, privateArea = privateArea, privateAreaType = privateAreaType, completed = completed })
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

    local function pushTo(p, zone, name)
        return p:trigger(actorIn(p, zone, name), 'pushDefault', 'push'):expectSucceeded()
    end

    local function talkInAmphitheatre(p, name)
        return talkTo(p, bahamut.zone.GRIDANIA_206, name, pastArea, amphitheatreType)
    end

    local function talkAtRootslake(p, name)
        return talkTo(p, bahamut.zone.SOUTH_SHROUD, name, pastArea, rootslakeType)
    end

    local function officer(p)
        return talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke')
    end

    local function accept(p)
        officer(p):expectDelegatedEvent('processEventFulkeStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(progOf(p) == 10)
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

    -- World master lines ride 0x0166-0x0168 with the text id at payload 0x04.
    local function worldLines(p)
        local lines = {}
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            if packet.opcode >= 0x0166 and packet.opcode <= 0x0168 then
                lines[#lines + 1] = packet.payload[5] + packet.payload[6] * 0x100
            end
        end

        return lines
    end

    local function lineCount(lines, textId)
        local count = 0
        for _, line in ipairs(lines) do
            if line == textId then count = count + 1 end
        end

        return count
    end

    -- Each expected text id is sent exactly once, in the listed order.
    local function expectLines(p, expected, step)
        local lines = worldLines(p)
        local at = 0
        for _, textId in ipairs(expected) do
            assert(lineCount(lines, textId) == 1, step .. ': text ' .. textId .. ' must be sent once, got ' .. lineCount(lines, textId))
            local found
            for index = at + 1, #lines do
                if lines[index] == textId then
                    found = index
                    break
                end
            end

            assert(found, step .. ': text ' .. textId .. ' must follow the previous line, got ' .. table.concat(lines, ','))
            at = found
        end

        return lines
    end

    -- The 0x0130 payload frames the event name as tag 0x02, bytes, NUL; the numeric parameters
    -- follow up to the 0x0F terminator (src/common/protocol/game/support/lua_params.h).
    local function delegatedNumbers(p, name)
        local sends = p.last and p.last.clientSends or {}
        for index = 1, #sends do
            local packet = sends[index]
            local payload = packet.payload
            if packet.opcode == 0x0130 then
                for at = 1, #payload - #name - 2 do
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

                        assert(#values > 0, name .. ' must carry a numeric argument')
                        return values
                    end
                end
            end
        end

        error(name .. ' was not delegated')
    end

    local function delegatedNumber(p, name)
        return delegatedNumbers(p, name)[1]
    end

    local function clearWarpNotice(p)
        local director = p:findDirector('AfterQuestWarpDirector')
        assert(director ~= 0, 'the warp must stage its retail notice director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
    end

    local function attendCeremony(p)
        moveTo(p, bahamut.zone.GRIDANIA_206, ceremonyPost.x, ceremonyPost.y, ceremonyPost.z)
        pushTo(p, bahamut.zone.GRIDANIA_206, ceremonyName):expectDelegatedEvent(dutyAsk)
            :expectNoDelegatedEvent('processEvent005')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent005')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPrivateArea(pastArea, amphitheatreType)
        p.player:completeZoneIn()
        clearWarpNotice(p)
        assert(progOf(p) == 20)
    end

    local function receiveEarthbreaker(p)
        talkInAmphitheatre(p, 'Com0g5_Papalymo_City'):expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent011')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent012')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(progOf(p) == 30)
    end

    local function prepareBattle(p)
        attendCeremony(p)
        receiveEarthbreaker(p)
        p.player:completeZoneIn()
    end

    local function enterBattle(p)
        moveTo(p, bahamut.zone.SOUTH_SHROUD, fieldPost.x, fieldPost.y, fieldPost.z)
        pushTo(p, bahamut.zone.SOUTH_SHROUD, entryName):expectDelegatedEvent(dutyAsk)
        p:advanceEvent(1):expectSucceeded():assertPrivateArea('SimpleContentCom0g501', 1)
        local director = p:findDirector(directorPath)
        assert(director ~= 0, 'entry must create the retail director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
        p.player:completeZoneIn()
    end

    local function killTarget(p, index)
        assert(p.app:mobPosition(targetBase + index) ~= nil, 'the duty must spawn its real combatants')
        p:damageMob(targetBase + index, 999999)
        assert(p.app:mobAIState(targetBase + index) == 'Dead')
    end

    local function defeatTargets(p, beforeLastTarget)
        p:tickContentUpdate():drain()
        for index = 0, 3 do
            if index == 3 and beforeLastTarget then beforeLastTarget() end

            killTarget(p, index)
        end

        p:tickContentUpdate():drain()
    end

    -- The win waits out its delay after the last kill. The final tick carries the win.
    local function waitForWinLines(p)
        for _ = 1, winDelayTicks - 1 do
            p:tickContentUpdate():drain()
            assert(progOf(p) == 30, 'the win waits its delay after the last kill')
        end

        p:tickContentUpdate():drain()
        assert(progOf(p) == 40)
        p:assertPrivateArea('SimpleContentCom0g501', 1)
    end

    -- The load out trails the win lines. The final tick carries the unbind and the warp.
    local function waitForExit(p)
        for _ = 1, exitDelayTicks - 1 do
            p:tickContentUpdate():drain()
            p:assertPrivateArea('SimpleContentCom0g501', 1)
        end

        p:tickContentUpdate():drain()
    end

    local function waitForWin(p)
        waitForWinLines(p)
        waitForExit(p)
    end

    local function winBattle(p)
        enterBattle(p)
        defeatTargets(p)
        waitForWin(p)
        p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea():assertPhase(questId, 3)
        assert(progOf(p) == 40)
        p.player:completeZoneIn()
    end

    local function enterRootslake(p)
        moveTo(p, bahamut.zone.SOUTH_SHROUD, fieldPost.x, fieldPost.y, fieldPost.z)
        pushTo(p, bahamut.zone.SOUTH_SHROUD, entryName):expectDelegatedEvent(joinAsk):expectNoDelegatedEvent(dutyAsk)
        p:advanceEvent(1):expectSucceeded()
            :assertZone(bahamut.zone.SOUTH_SHROUD):assertPrivateArea(pastArea, rootslakeType)
        p.player:completeZoneIn()
    end

    local function readyToFinish()
        local p = start()
        accept(p)
        prepareBattle(p)
        winBattle(p)
        enterRootslake(p)
        assert(progOf(p) == 40)
        return p
    end

    local function finalTalk(p)
        return talkAtRootslake(p, 'Com0g5_Urianger_Field'):expectDelegatedEvent('processEvent030')
    end

    local function settlementLines(p)
        return messageCount(p, 0x0139, 0x2E, 33935) + messageCount(p, nil, 0x04, 25086) +
            messageCount(p, nil, 0x04, OBTAIN_ITEM)
    end

    -- sqrwa carries the EXP, 1, then the calibrated reward slot selectors 1 and 5.
    local function expectRewardWindow(p)
        p:expectDelegatedEvent('sqrwa'):assertHasQuest(questId):assertPrivateArea(pastArea, rootslakeType)
        local args = delegatedNumbers(p, 'sqrwa')
        assert(table.concat(args, ',') == '1891,1,1,5', 'sqrwa must carry 1891,1,1,5, got ' .. table.concat(args, ','))
        assert(settlementLines(p) == 0, 'the reward window opens before settlement')
        assert(progOf(p) == 40)
    end

    local function finish(p)
        finalTalk(p):expectNoDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded()
        expectRewardWindow(p)
        p:advanceEvent():expectSucceeded():expectEnd():expectNoDelegatedEvent('sqrwa'):assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'settlement must grant EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'settlement must complete once')
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 1, 'settlement must award the Serpent Seals once')
        p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea()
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
            if type(row) == 'table' and row.uniqueId == name then
                return row
            end
        end
    end

    it('declares native EXP, 300 Serpent Seals, a party field battle and its retail rows', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1891)
        assert(reward.seal_company == bahamut.grandCompany.TWIN_ADDER and reward.seal_amount == 300)
        assert(reward.consume == nil and reward.items == nil)
        assert(rawget(quest, 'flags') == nil, 'Urianger no longer waits on a Papalymo flag')
        assert(quest.contentAreas.field.maxPartySize == 3)
        assert(bahamut.instance.lookup.SimpleContentCom0g501 == 'South_Shroud/Their_Finest_Hour')
        for _, case in ipairs({ { 0, ceremonyName }, { 1, ceremonyName }, { 2, entryName }, { 3, entryName } }) do
            local row = findRow(quest.phases[case[1]], case[2])
            assert(row ~= nil, 'phase ' .. case[1] .. ' must arm ' .. case[2])
            assert(row.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and row.icon == bahamut.questIcon.HIDE)
            assert(row.push == true and row.talk == false)
        end

        local papalymo = findRow(quest.phases[1], 'Com0g5_Papalymo_City')
        assert(papalymo.enpc == bahamut.enpcClass.PAPALYMO_SCENE and papalymo.icon == bahamut.questIcon.MAP)
        local urianger = findRow(quest.phases[3], 'Com0g5_Urianger_Field')
        assert(urianger.enpc == bahamut.enpcClass.URIANGER_1060009 and urianger.icon == bahamut.questIcon.PLATE)
        assert(urianger.when == nil, 'Urianger is marked on arrival')
        local fieldPapalymo = findRow(quest.phases[3], 'Com0g5_Papalymo_Field')
        assert(fieldPapalymo.enpc == bahamut.enpcClass.PAPALYMO_SCENE and fieldPapalymo.icon == nil)
        assert(next(quest.phases[4]) == nil and quest.phases[5] == nil, 'completion lands on journal phase 4')
    end)

    it('refuses the offer without its catalog prerequisite', function()
        local p = start(true)
        officer(p):expectNoDelegatedEvent('processEventFulkeStart'):assertNoQuest(questId)
    end)

    it('refuses the offer below level 25', function()
        local p = start(false, 24)
        officer(p):expectNoDelegatedEvent('processEventFulkeStart'):assertNoQuest(questId)
    end)

    it('refuses the offer to a Disciple of the Hand', function()
        local p = start(false, 25, 29)
        officer(p):expectNoDelegatedEvent('processEventFulkeStart'):assertNoQuest(questId)
    end)

    it('refuses the offer to another company', function()
        local p = start()
        chat(p, '!setgc 3 11')
        officer(p):expectNoDelegatedEvent('processEventFulkeStart'):assertNoQuest(questId)
    end)

    -- It Kills with Fire offers on the same officer to an enlisted level-30 member.
    it('offers Their Finest Hour over It Kills with Fire to an enlisted member', function()
        local p = start(false, 30)
        chat(p, '!setgc 2 11')
        accept(p)
        p:assertNoQuest(bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA)
    end)

    it('clears Fulke\'s offer mark, hands over the invitation and arms the hidden ceremony trigger on accept', function()
        local p = start()
        -- The overlay only reaches a session whose zone-in completed, as a live one has.
        p.player:completeZoneIn()
        officer(p):expectDelegatedEvent('processEventFulkeStart')
        p:advanceEvent(1):expectSucceeded()
            :expectQuestGraphic(p.app:scriptActorId(bahamut.zone.ADDERS_NEST, 'Serpent_Fulke'), bahamut.questGraphic.NONE)
        -- addQuest prints 'accepted' with the journal line, so the invitation follows both.
        expectLines(p, { QUEST_ACCEPTED, JOURNAL_UPDATED, bahamut.gameMessage.OBTAIN_KEY_ITEM }, 'accept')
        p:assertPhase(questId, 0)
        p:assertQuestEnpc(questId, bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, bahamut.questIcon.NONE)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, ceremonyName)
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, entryName)
    end)

    it('repeats Fulke\'s ceremony reminder at Prog 10', function()
        local p = start()
        accept(p)
        officer(p):expectDelegatedEvent('followEvent005'):expectNoDelegatedEvent('processEventFulkeStart')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    for _, prog in ipairs({ 30, 40 }) do
        it('disarms and ignores the ceremony trigger at Prog ' .. prog, function()
            local p = startAt(prog, bahamut.zone.GRIDANIA_206)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, ceremonyName)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
            moveTo(p, bahamut.zone.GRIDANIA_206, ceremonyPost.x, ceremonyPost.y, ceremonyPost.z)
            pushTo(p, bahamut.zone.GRIDANIA_206, ceremonyName):expectNoDelegatedEvent(dutyAsk)
                :expectNoDelegatedEvent(joinAsk)
            p:assertPublicArea()
            assert(progOf(p) == prog)
        end)
    end

    for _, prog in ipairs({ 20, 30, 40 }) do
        it('plays no Their Finest Hour event on Fulke at Prog ' .. prog, function()
            local p = startAt(prog, bahamut.zone.ADDERS_NEST)
            officer(p):expectNoDelegatedEvent('processEventFulkeStart'):expectNoDelegatedEvent('followEvent005')
            assert(progOf(p) == prog)
        end)
    end

    -- The push circle is the engine's, so the script's own position gate is driven on the fixture.
    it('ignores a ceremony push beyond 14 yalms or 6 yalms of height from the post', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local push = sectionFor(quest, 10, bahamut.zone.GRIDANIA_206, ceremonyName).onPush
        quest.getProg = function() return 10 end
        for _, offset in ipairs({ { 14.1, 0 }, { 0, 6.1 }, { 0, -6.1 } }) do
            local ended = 0
            local player =
            {
                isDead = function() return false end,
                getPrivateArea = function() return nil end,
                getPos = function()
                    return { [0] = ceremonyPost.x + offset[1], [1] = ceremonyPost.y + offset[2], [2] = ceremonyPost.z }
                end,
                endEvent = function() ended = ended + 1 end,
                runEventFunction = function(_, name)
                    error('a push off the post must not reach ' .. tostring(name))
                end,
            }
            push(player, {}, { isValid = function() return true end })
            assert(ended == 1, 'a push off the post ends its event once')
        end
    end)

    it('disarms the field entry until Prog 30', function()
        local p = startAt(20, bahamut.zone.GRIDANIA_206)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, entryName)
        moveTo(p, bahamut.zone.SOUTH_SHROUD, fieldPost.x, fieldPost.y, fieldPost.z)
        pushTo(p, bahamut.zone.SOUTH_SHROUD, entryName):expectNoDelegatedEvent(dutyAsk):expectNoDelegatedEvent(joinAsk)
        p:assertPublicArea()
        assert(progOf(p) == 20)
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('stays on the public path without the cutscene when the ceremony ask answers ' .. answer, function()
            local p = start()
            accept(p)
            moveTo(p, bahamut.zone.GRIDANIA_206, ceremonyPost.x, ceremonyPost.y, ceremonyPost.z)
            pushTo(p, bahamut.zone.GRIDANIA_206, ceremonyName):expectDelegatedEvent(dutyAsk)
            p:advanceEvent(answer):expectSucceeded():expectNoDelegatedEvent('processEvent005')
            p:assertZone(bahamut.zone.GRIDANIA_206):assertPublicArea()
            assert(progOf(p) == 10)
        end)
    end

    it('lands the ceremony in the amphitheatre instance with Papalymo marked', function()
        local p = start()
        accept(p)
        assert(p.app:scriptActorId(bahamut.zone.GRIDANIA_206, 'Com0g5_Papalymo_City') == 0,
            'Papalymo must stand only inside the amphitheatre instance')
        attendCeremony(p)
        p:assertPhase(questId, 1)
        p:assertQuestEnpc(questId, bahamut.enpcClass.PAPALYMO_SCENE, bahamut.questIcon.MAP, 'Com0g5_Papalymo_City')
        p:assertQuestEnpc(questId, bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, -1)
    end)

    -- The harness exposes no player position or key item package, so the ceremony
    -- warp and the invitation's removal are read off the fixture's section handler.
    local function runCeremonyPush(answer, transitionResult)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local push = sectionFor(quest, 10, bahamut.zone.GRIDANIA_206, ceremonyName).onPush
        assert(type(push) == 'function', 'the Prog 10 section must push the ceremony trigger')
        quest.getProg = function() return 10 end
        quest.transition = function() return transitionResult end
        quest.kickNoticeDirector = function() end
        local held = { [bahamut.item.CEREMONY_INVITATION] = true }
        local run = { removed = {}, events = {}, warps = {} }
        local player =
        {
            isDead = function() return false end,
            getPrivateArea = function() return nil end,
            getPos = function() return { [0] = ceremonyPost.x, [1] = ceremonyPost.y, [2] = ceremonyPost.z } end,
            endEvent = function() end,
            getQuest = function() return { updateENpcs = function() end } end,
            getItemPackage = function()
                return
                {
                    hasItem = function(_, itemId) return held[itemId] == true end,
                    removeItem = function(_, itemId)
                        run.removed[#run.removed + 1] = itemId
                        held[itemId] = nil
                    end,
                }
            end,
        }
        local oldCallClientFunction = _G.callClientFunction
        local oldGetWorldManager = _G.getWorldManager
        _G.callClientFunction = function(_, _, _, _, name)
            run.events[#run.events + 1] = name
            return answer
        end
        _G.getWorldManager = function()
            return
            {
                warpToPrivateArea = function(_, _, name, level, x, y, z, rot)
                    run.warps[#run.warps + 1] = { name = name, level = level, x = x, y = y, z = z, rot = rot }
                end,
            }
        end
        local ok, err = pcall(push, player, {}, { isValid = function() return true end })
        _G.callClientFunction = oldCallClientFunction
        _G.getWorldManager = oldGetWorldManager
        assert(ok, err)
        return run
    end

    it('removes the invitation and lands the ceremony at the amphitheatre landing', function()
        local run = runCeremonyPush(1, 'applied')
        assert(#run.events == 2 and run.events[1] == dutyAsk and run.events[2] == 'processEvent005',
            'Duty calls precedes the cutscene')
        assert(#run.removed == 1 and run.removed[1] == bahamut.item.CEREMONY_INVITATION, 'the invitation is removed once')
        assert(#run.warps == 1, 'the ceremony warps once')
        local warp = run.warps[1]
        assert(warp.name == pastArea and warp.level == amphitheatreType)
        assert(math.abs(warp.x - landing.x) < 0.001 and math.abs(warp.y - landing.y) < 0.001 and
            math.abs(warp.z - landing.z) < 0.001 and math.abs(warp.rot - landing.rot) < 0.001,
            'the ceremony lands on the owner placement in the bowl')
    end)

    it('keeps the invitation when Duty calls is declined or the advance is refused', function()
        local declined = runCeremonyPush(0, 'applied')
        assert(#declined.events == 1 and declined.events[1] == dutyAsk, 'a declined ask plays no cutscene')
        assert(#declined.removed == 0 and #declined.warps == 0, 'a declined ask keeps the invitation and stays put')
        local refused = runCeremonyPush(1, 'refused')
        assert(#refused.removed == 0 and #refused.warps == 0, 'a refused advance keeps the invitation and stays put')
    end)

    -- A key item left over from an interrupted step is removed at the next talk that would
    -- have dropped it, driven on the fixture's section handlers.
    local function runLeftoverTalk(prog, zone, name, held)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local talk = sectionFor(quest, prog, zone, name).onTrigger
        assert(type(talk) == 'function', name .. ' must talk at Prog ' .. prog)
        quest.getProg = function() return prog end
        quest.getCharVar = function() return 1 end
        quest.transition = function() return 'applied' end
        local run = { removed = {}, added = {}, warps = {} }
        local player =
        {
            hasCompletedQuest = function() return false end,
            getPrivateArea = function() return { name = pastArea, type = 1 } end,
            endEvent = function() end,
            sendGameMessage = function() end,
            getQuest = function() return { updateENpcs = function() end } end,
            getItemPackage = function()
                return
                {
                    hasItem = function(_, itemId) return held[itemId] == true end,
                    addItem = function(_, itemId)
                        run.added[#run.added + 1] = itemId
                        held[itemId] = true
                        return bahamut.invError.SUCCESS
                    end,
                    removeItem = function(_, itemId)
                        run.removed[#run.removed + 1] = itemId
                        held[itemId] = nil
                    end,
                }
            end,
        }
        local oldCallClientFunction = _G.callClientFunction
        local oldGetWorldManager = _G.getWorldManager
        local oldGetWorldMaster = _G.getWorldMaster
        _G.callClientFunction = function() end
        _G.getWorldMaster = function() return { actorId = 0x5FF80001 } end
        _G.getWorldManager = function()
            return
            {
                warpToPublicArea = function(_, _, x, y, z, rot)
                    run.warps[#run.warps + 1] = { x = x, y = y, z = z, rot = rot }
                end,
            }
        end
        local ok, err = pcall(talk, player, {}, { isValid = function() return true end })
        _G.callClientFunction = oldCallClientFunction
        _G.getWorldManager = oldGetWorldManager
        _G.getWorldMaster = oldGetWorldMaster
        assert(ok, err)
        return run, held
    end

    it('removes a leftover invitation at Papalymo\'s Earthbreaker talk', function()
        local run, held = runLeftoverTalk(20, bahamut.zone.GRIDANIA_206, 'Com0g5_Papalymo_City',
            { [bahamut.item.CEREMONY_INVITATION] = true })
        assert(#run.added == 1 and run.added[1] == bahamut.item.EARTHBREAKER, 'Papalymo hands over Earthbreaker')
        assert(#run.removed == 1 and run.removed[1] == bahamut.item.CEREMONY_INVITATION, 'the invitation is removed once')
        assert(held[bahamut.item.CEREMONY_INVITATION] == nil and held[bahamut.item.EARTHBREAKER] == true)
        assert(#run.warps == 1, 'he returns the player once')
        local warp = run.warps[1]
        assert(warp.x == gateReturn.x and warp.y == gateReturn.y and warp.z == gateReturn.z and warp.rot == gateReturn.rot,
            'he returns the player outside the shut public gate')
    end)

    it('removes leftover Earthbreaker and invitation at Urianger\'s turn-in', function()
        local run, held = runLeftoverTalk(40, bahamut.zone.SOUTH_SHROUD, 'Com0g5_Urianger_Field',
            { [bahamut.item.CEREMONY_INVITATION] = true, [bahamut.item.EARTHBREAKER] = true })
        assert(#run.removed == 2 and run.removed[1] == bahamut.item.EARTHBREAKER and
            run.removed[2] == bahamut.item.CEREMONY_INVITATION, 'both leftovers are removed once')
        assert(next(held) == nil and #run.added == 0)
        assert(#run.warps == 1 and run.warps[1].x == fieldPost.x and run.warps[1].z == fieldPost.z,
            'the turn-in returns the player to the public Rootslake')
    end)

    -- Urianger's turn-in on the fixture's section handler, logging each client call,
    -- endEvent, transition and warp in order. A paid milestone skips admission.
    local function runUriangerTurnIn(paid)
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local talk = sectionFor(quest, 40, bahamut.zone.SOUTH_SHROUD, 'Com0g5_Urianger_Field').onTrigger
        local log = {}
        quest.getProg = function() return 40 end
        quest.getCharVar = function() return paid and 1 or 0 end
        quest.transition = function(_, _, spec)
            log[#log + 1] = 'transition:' .. spec.milestone
            return 'applied'
        end
        local player =
        {
            hasCompletedQuest = function() return false end,
            hasQuest = function() return false end,
            getPrivateArea = function() return { name = pastArea, type = 1 } end,
            endEvent = function() log[#log + 1] = 'endEvent' end,
            getQuest = function() return { updateENpcs = function() end } end,
            getItemPackage = function() return { hasItem = function() return false end } end,
        }
        local oldCallClientFunction = _G.callClientFunction
        local oldGetWorldManager = _G.getWorldManager
        local oldCheck = bahamut.questReward.check
        _G.callClientFunction = function(_, _, _, _, event, ...)
            log[#log + 1] = table.concat({ event, ... }, ',')
        end
        _G.getWorldManager = function()
            return { warpToPublicArea = function() log[#log + 1] = 'warp' end }
        end
        bahamut.questReward.check = function()
            assert(not paid, 'a paid milestone skips admission')
            return bahamut.invError.SUCCESS
        end
        local ok, err = pcall(talk, player, {}, { isValid = function() return true end })
        _G.callClientFunction = oldCallClientFunction
        _G.getWorldManager = oldGetWorldManager
        bahamut.questReward.check = oldCheck
        assert(ok, err)
        return table.concat(log, ' ')
    end

    it('opens the reward window between Urianger\'s talk and the settlement', function()
        local order = runUriangerTurnIn(false)
        assert(order == 'processEvent030,0 sqrwa,1891,1,1,5 endEvent transition:completion:event warp',
            'talk, reward window, end, settle, then warp; got ' .. order)
    end)

    it('retries a paid completion without another reward window', function()
        local order = runUriangerTurnIn(true)
        assert(order == 'processEvent030,0 endEvent transition:completion:event warp',
            'a paid milestone only retries completion; got ' .. order)
    end)

    it('plays the amphitheatre bystander lines without advancing', function()
        local p = startAt(20, bahamut.zone.GRIDANIA_206, pastArea, amphitheatreType)
        for _, speaker in ipairs(
            {
                { 'Com0g5_Odhinek',   'processEvent010_1' },
                { 'Com0g5_Ceinguled', 'processEvent010_2' },
                { 'Com0g5_Telent',    'processEvent010_3' },
                { 'Com0g5_Zuzupoja',  'processEvent010_4' },
                { 'Com0g5_Sansa',     'processEvent010_5' },
            }) do
            talkInAmphitheatre(p, speaker[1]):expectDelegatedEvent(speaker[2])
            p:advanceEvent():expectSucceeded():assertPrivateArea(pastArea, amphitheatreType)
            assert(progOf(p) == 20, speaker[1] .. ' must hold Prog 20')
        end
    end)

    it('hands over Earthbreaker in Papalymo\'s one talk and returns to the public gate', function()
        local p = start()
        accept(p)
        attendCeremony(p)
        receiveEarthbreaker(p)
        expectLines(p, { bahamut.gameMessage.OBTAIN_KEY_ITEM, JOURNAL_UPDATED }, 'Earthbreaker')
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPublicArea():assertPhase(questId, 2)
        p.player:completeZoneIn()
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, ceremonyName)
    end)

    it('asks back into the amphitheatre instance at Prog 20 without the cutscene', function()
        local p = startAt(20, bahamut.zone.GRIDANIA_206)
        moveTo(p, bahamut.zone.GRIDANIA_206, ceremonyPost.x, ceremonyPost.y, ceremonyPost.z)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, ceremonyName)
        pushTo(p, bahamut.zone.GRIDANIA_206, ceremonyName):expectDelegatedEvent(joinAsk):expectNoDelegatedEvent(dutyAsk)
        p:advanceEvent(1):expectSucceeded():expectNoDelegatedEvent('processEvent005')
            :assertZone(bahamut.zone.GRIDANIA_206):assertPrivateArea(pastArea, amphitheatreType)
        assert(progOf(p) == 20, 'the return must not advance')
    end)

    it('lands the Prog 20 return on the owner landing spot', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local push = sectionFor(quest, 20, bahamut.zone.GRIDANIA_206, ceremonyName).onPush
        quest.getProg = function() return 20 end
        local warps = {}
        local player =
        {
            isDead = function() return false end,
            getPrivateArea = function() return nil end,
            getPos = function() return { [0] = ceremonyPost.x, [1] = ceremonyPost.y, [2] = ceremonyPost.z } end,
            endEvent = function() end,
        }
        local oldCallClientFunction = _G.callClientFunction
        local oldGetWorldManager = _G.getWorldManager
        _G.callClientFunction = function() return 1 end
        _G.getWorldManager = function()
            return
            {
                warpToPrivateArea = function(_, _, name, level, x, y, z, rot)
                    warps[#warps + 1] = { name = name, level = level, x = x, y = y, z = z, rot = rot }
                end,
            }
        end
        local ok, err = pcall(push, player, {}, { isValid = function() return true end })
        _G.callClientFunction = oldCallClientFunction
        _G.getWorldManager = oldGetWorldManager
        assert(ok, err)
        assert(#warps == 1 and warps[1].name == pastArea and warps[1].level == amphitheatreType)
        assert(warps[1].x == landing.x and warps[1].y == landing.y and warps[1].z == landing.z and warps[1].rot == landing.rot,
            'the return lands where the ceremony does')
    end)

    -- Class 5900003 starts DoorStandard's open scheduler at spawn, and the pair binds the
    -- client fst_f0_twn01 layout 321 door group isgrp_002952.
    it('spawns the amphitheatre gate open on its map object in the instance', function()
        local app = bahamut.test.newApplication()
        local player = app:newPlayer(
            {
                zoneId = bahamut.zone.GRIDANIA_206,
                privateArea = pastArea,
                privateAreaType = amphitheatreType,
                x = landing.x,
                y = landing.y,
                z = landing.z,
                quests = { { id = questId, phase = 1 } },
            })
        local gate = app:scriptActorId(bahamut.zone.GRIDANIA_206, 'Com0g5_Amphitheatre_Gate', pastArea, amphitheatreType)
        assert(gate ~= 0, 'the open gate must resolve from the instance roster')
        local login = player:login()
        assert(login.succeeded, 'the instance login must succeed')
        local function contains(payload, expected)
            for offset = 1, #payload - #expected + 1 do
                local matches = true
                for byte = 1, #expected do
                    matches = matches and payload[offset + byte - 1] == expected[byte]
                end

                if matches then return true end
            end

            return false
        end

        -- Big-endian Int32 class 5900003, then the tail's layout 321 and instance 2952; the
        -- 0x00D8 binding carries little-endian instance and layout.
        local class = { 0, 0, 0x5A, 0x06, 0xE3 }
        local tail = { 0, 0, 0, 1, 0x41, 0, 0, 0, 0x0B, 0x88 }
        local binding = { 0x88, 0x0B, 0, 0, 0x41, 0x01, 0, 0 }
        local foundClass, foundTail, foundBinding = false, false, false
        for index = 1, #login.zoneInClientSends do
            local packet = login.zoneInClientSends[index]
            if packet.sourceId == gate then
                if packet.opcode == 0x00CC then
                    foundClass = foundClass or contains(packet.payload, class)
                    foundTail = foundTail or contains(packet.payload, tail)
                elseif packet.opcode == 0x00D8 then
                    foundBinding = foundBinding or contains(packet.payload, binding)
                end
            end
        end

        assert(foundClass, 'the gate must spawn as the open DoorStandard class')
        assert(foundTail, 'the gate must receive its layout and instance in the spawn packet')
        assert(foundBinding, 'the gate must be bound to its map object')
    end)

    it('leaves the amphitheatre through its fence at Prog 20 and asks back in', function()
        local p = startAt(20, bahamut.zone.GRIDANIA_206, pastArea, amphitheatreType)
        local fence = actorIn(p, bahamut.zone.GRIDANIA_206, 'Com0g5_Amphitheatre_Exit', pastArea, amphitheatreType)
        p:trigger(fence, 'caution', 'push'):expectSucceeded()
        p:assertPrivateArea(pastArea, amphitheatreType)
        p:trigger(fence, 'exit', 'push'):expectSucceeded()
        p:assertZone(bahamut.zone.GRIDANIA_206):assertPublicArea():assertPhase(questId, 1)
        assert(progOf(p) == 20, 'leaving the instance must not change Prog')
        p.player:completeZoneIn()
        moveTo(p, bahamut.zone.GRIDANIA_206, ceremonyPost.x, ceremonyPost.y, ceremonyPost.z)
        pushTo(p, bahamut.zone.GRIDANIA_206, ceremonyName):expectDelegatedEvent(joinAsk)
        p:advanceEvent(1):expectSucceeded():assertPrivateArea(pastArea, amphitheatreType)
        assert(progOf(p) == 20)
    end)

    it('leaves the Rootslake instance through its fence at Prog 40 and asks back in', function()
        local p = startAt(40, bahamut.zone.SOUTH_SHROUD, pastArea, rootslakeType)
        local fence = actorIn(p, bahamut.zone.SOUTH_SHROUD, 'Com0g5_Rootslake_Exit', pastArea, rootslakeType)
        p:trigger(fence, 'exit', 'push'):expectSucceeded()
        p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea():assertPhase(questId, 3)
        assert(progOf(p) == 40, 'leaving the instance must not change Prog')
        p.player:completeZoneIn()
        enterRootslake(p)
        assert(progOf(p) == 40)
        p:assertHasQuest(questId)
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
            local entry = sectionFor(quest, 30, bahamut.zone.SOUTH_SHROUD, entryName)
            assert(entry ~= nil and type(entry.onPush) == 'function', 'the Prog 30 section must push the field entry')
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

    it('prints bound, quest items, objective and then the timer on duty entry', function()
        local p = startAt(30, bahamut.zone.SOUTH_SHROUD)
        enterBattle(p)
        p:tickContentUpdate():drain()
        local lines = expectLines(p,
            {
                bahamut.gameMessage.BOUND_BY_DUTY,
                bahamut.gameMessage.M51_QUEST_ITEMS_DUTY_CAN_USED,
                bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP,
            }, 'entry')
        assert(lineCount(lines, bahamut.gameMessage.TIME_REMAINING) == 0, 'the timer line trails the objective')
        for _ = 2, 5 do
            p:tickContentUpdate():drain()
            assert(lineCount(worldLines(p), bahamut.gameMessage.TIME_REMAINING) == 0, 'no timer line before 5 s')
        end

        p:tickContentUpdate():drain()
        expectLines(p, { bahamut.gameMessage.TIME_REMAINING }, 'timer')
    end)

    it('requires the golem and all three tenders before the win', function()
        local p = startAt(30, bahamut.zone.SOUTH_SHROUD)
        enterBattle(p)
        p:tickContentUpdate():drain()
        killTarget(p, 0)
        for _ = 1, winDelayTicks + 2 do
            p:tickContentUpdate():drain()
        end

        p:assertPrivateArea('SimpleContentCom0g501', 1)
        assert(progOf(p) == 30, 'the golem alone does not complete the duty')
        for index = 1, 3 do
            killTarget(p, index)
        end

        p:tickContentUpdate():drain()
        waitForWin(p)
        p:assertPublicArea()
        assert(progOf(p) == 40)
    end)

    it('wins with objectives complete and journal, then unbinds and loads out to the public Rootslake', function()
        local p = start()
        accept(p)
        prepareBattle(p)
        enterBattle(p)
        defeatTargets(p)
        waitForWinLines(p)
        local lines = expectLines(p, { bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, JOURNAL_UPDATED }, 'win')
        assert(lineCount(lines, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 0, 'the unbind waits for the load out')
        waitForExit(p)
        expectLines(p, { bahamut.gameMessage.UNBOUND_FROM_DUTY }, 'exit')
        p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea():assertPhase(questId, 3)
        assert(progOf(p) == 40)
        p.player:completeZoneIn()
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        p:assertQuestEnpc(questId, bahamut.enpcClass.URIANGER_1060009, bahamut.questIcon.PLATE, 'Com0g5_Urianger_Field')
        p:assertQuestEnpc(questId, bahamut.enpcClass.PAPALYMO_SCENE, bahamut.questIcon.NONE, 'Com0g5_Papalymo_Field')
    end)

    it('asks Enter this instance? at Prog 40 into the Rootslake instance', function()
        local p = startAt(40, bahamut.zone.SOUTH_SHROUD)
        for _, name in ipairs({ 'Com0g5_Papalymo_Field', 'Com0g5_Urianger_Field' }) do
            assert(p.app:scriptActorId(bahamut.zone.SOUTH_SHROUD, name) == 0, name .. ' must stand only inside the instance')
        end

        enterRootslake(p)
        assert(progOf(p) == 40, 'entering must not advance')
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('stays on the public Rootslake when the instance ask answers ' .. answer, function()
            local p = startAt(40, bahamut.zone.SOUTH_SHROUD)
            moveTo(p, bahamut.zone.SOUTH_SHROUD, fieldPost.x, fieldPost.y, fieldPost.z)
            pushTo(p, bahamut.zone.SOUTH_SHROUD, entryName):expectDelegatedEvent(joinAsk)
            p:advanceEvent(answer):expectSucceeded()
            p:assertZone(bahamut.zone.SOUTH_SHROUD):assertPublicArea()
            assert(progOf(p) == 40)
        end)
    end

    it('passes successive arguments 0, 1 and then 2 to Papalymo at the Rootslake', function()
        local p = startAt(40, bahamut.zone.SOUTH_SHROUD, pastArea, rootslakeType)
        for _, arg in ipairs({ 0, 1, 2, 2 }) do
            talkAtRootslake(p, 'Com0g5_Papalymo_Field'):expectDelegatedEvent('processEvent020')
            assert(delegatedNumber(p, 'processEvent020') == arg, 'Papalymo must pass arg4 ' .. arg)
            p:advanceEvent():expectSucceeded():expectEnd()
            assert(progOf(p) == 40)
        end
    end)

    for _, case in ipairs(
        {
            { name = 'without the sibling fifth quests', completed = {}, arg = 0 },
            {
                name = 'once both sibling fifth quests are complete',
                completed =
                {
                    bahamut.quest.grandCompany.immortalFlames.BURNING_MAN,
                    bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN,
                },
                arg = 1,
            },
            {
                name = 'with only one sibling fifth quest complete',
                completed = { bahamut.quest.grandCompany.immortalFlames.BURNING_MAN },
                arg = 0,
            },
        }) do
        it('passes arg4 ' .. case.arg .. ' to Urianger ' .. case.name, function()
            local p = startAt(40, bahamut.zone.SOUTH_SHROUD, pastArea, rootslakeType, case.completed)
            finalTalk(p)
            assert(delegatedNumber(p, 'processEvent030') == case.arg)
        end)
    end

    it('completes the full production route, awards 300 seals and returns to the public Rootslake', function()
        finish(readyToFinish())
    end)

    it('refuses Urianger at a full seal wallet before the final talk', function()
        local p = readyToFinish()
        chat(p, '!addcurrency ' .. sealItem .. ' 9900')
        talkAtRootslake(p, 'Com0g5_Urianger_Field'):expectEnd():expectNoDelegatedEvent('processEvent030')
            :expectNoDelegatedEvent('sqrwa'):assertHasQuest(questId)
        assert(progOf(p) == 40, 'a refused wallet keeps the turn-in open')
        assert(p.player:getCharVar(milestoneName) == 0, 'a refused wallet must not mark the reward as paid')
        chat(p, '!delcurrency ' .. sealItem .. ' 300')
        finish(p)
    end)

    it('grants only once on duplicate paying NPC talk', function()
        local p = readyToFinish()
        finish(p)
        p.player:completeZoneIn()
        pushTo(p, bahamut.zone.SOUTH_SHROUD, entryName):expectNoDelegatedEvent(joinAsk):assertNoQuest(questId)
        p:assertPublicArea()
        talkAtRootslake(p, 'Com0g5_Urianger_Field'):expectNoDelegatedEvent('processEvent030')
            :expectNoDelegatedEvent('sqrwa'):assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('retries an interrupted final scene without another battle', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!release')
        p:assertHasQuest(questId)
        assert(progOf(p) == 40)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    it('refuses a replacement run while the final scene is open', function()
        local p = startAt(40, bahamut.zone.SOUTH_SHROUD, pastArea, rootslakeType)
        finalTalk(p)
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 40)
        p:advanceEvent():expectSucceeded():expectNoDelegatedEvent('sqrwa'):assertHasQuest(questId)
        assert(progOf(p) == 40)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('refuses a replacement run while the reward window is open', function()
        local p = startAt(40, bahamut.zone.SOUTH_SHROUD, pastArea, rootslakeType)
        finalTalk(p)
        p:advanceEvent():expectSucceeded()
        expectRewardWindow(p)
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 40)
        p:advanceEvent():expectSucceeded():assertHasQuest(questId)
        assert(progOf(p) == 40)
        assert(settlementLines(p) == 0, 'a replaced run settles nothing')
        p:assertPrivateArea(pastArea, rootslakeType)
    end)

    it('does not credit an old battle to a replacement quest', function()
        local p = startAt(30, bahamut.zone.SOUTH_SHROUD)
        enterBattle(p)
        defeatTargets(p, function()
            chat(p, '!quest remove ' .. questId)
            chat(p, '!quest add ' .. questId)
            p.player:seedCharVar(progName, 30)
        end)
        p:assertPublicArea():assertHasQuest(questId)
        assert(progOf(p) == 30)
        assert(p.player:getCharVar('Quest[' .. questId .. ']Milestone:battle:won') == 0)
    end)

    describe('content script', function()
        local starterId = 0x100
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001
        local contentName = 'SimpleContentCom0g501'
        local spawnIds = bahamut.battleNpcSpawn.SOUTH_SHROUD

        -- One module load per case; the mocks record every send, disposal, warp and transition.
        local function load()
            local rec = { ops = {}, spawns = {} }
            local hp = {}
            local area

            local worldManager = {}
            worldManager.spawnBattleNpcById = function(spawnId)
                rec.spawns[#rec.spawns + 1] = spawnId
                local mob = { actorId = mobBase + #rec.spawns - 1 }
                mob.changeState = function() end
                hp[mob.actorId] = 1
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
                                has = function(player, itemId) return player.held[itemId] == true end,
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
                }
                return 'applied'
            end
            questRun.updateENpcs = function() end

            local starter =
            {
                actorId = starterId,
                dead = false,
                prog = 30,
                pos = { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z },
                held = { [bahamut.item.EARTHBREAKER] = true },
            }
            starter.isDead = function(self) return self.dead end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getQuest = function() return questRun end
            starter.getCharVar = function(self) return self.prog end
            starter.getPos = function(self) return self.pos end
            starter.getActorInInstance = function(_, actorId)
                local value = hp[actorId]
                return value ~= nil and { getHP = function() return value end } or nil
            end
            starter.getItemPackage = function(self, package)
                return
                {
                    removeItem = function(_, itemId, quantity)
                        rec.ops[#rec.ops + 1] = { tag = 'dispose', itemId = itemId, package = package, quantity = quantity }
                        self.held[itemId] = nil
                    end,
                }
            end

            local director = { addMember = function() end, startContentGroup = function() end }
            area = { contentAreaId = 1, runId = 1, mobs = {} }
            area.getMobs = function(self) return self.mobs end
            area.getContentDirector = function() return director end
            area.sendGameMessage = function(_, _, id, _, param, count)
                rec.ops[#rec.ops + 1] = { tag = 'msg', id = id, param = param, count = count }
            end
            area.contentFinished = function()
                rec.ops[#rec.ops + 1] = { tag = 'finished' }
            end

            content.onCreate(starter, area, director)
            starter.privateArea = { name = contentName, type = 1, instance = 1 }

            local function kill(actorId)
                hp[actorId] = 0
                for index, mob in ipairs(area.mobs) do
                    if mob.actorId == actorId then
                        table.remove(area.mobs, index)
                        break
                    end
                end
            end

            return
            {
                rec = rec,
                area = area,
                starter = starter,
                content = content,
                questRun = questRun,
                kill = kill,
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

        local function killAll(w)
            for index = 0, 3 do
                w.kill(mobBase + index)
            end
        end

        it('spawns the golem and its three tenders and prints the entry lines in retail order', function()
            local w = load()
            assert(#w.rec.spawns == 4 and w.rec.spawns[1] == spawnIds.CLAY_GOLEM_1 and
                w.rec.spawns[2] == spawnIds.GOLEM_TENDER_1 and w.rec.spawns[3] == spawnIds.GOLEM_TENDER_2 and
                w.rec.spawns[4] == spawnIds.GOLEM_TENDER_3)
            w.tick()
            local lines = opsTagged(w.rec, 'msg')
            assert(#lines == 3, 'entry prints three lines, got ' .. #lines)
            assert(lines[1].id == bahamut.gameMessage.BOUND_BY_DUTY)
            assert(lines[2].id == bahamut.gameMessage.M51_QUEST_ITEMS_DUTY_CAN_USED)
            assert(lines[3].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                lines[3].param == bahamut.displayName.CLAY_GOLEM and lines[3].count == 4)
            assert(#opsTagged(w.rec, 'engage') == 4, 'the whole group engages the owner')
            w.tick(4)
            assert(#opsTagged(w.rec, 'msg') == 3, 'the timer line waits 5 s')
            w.tick()
            lines = opsTagged(w.rec, 'msg')
            assert(#lines == 4 and lines[4].id == bahamut.gameMessage.TIME_REMAINING and lines[4].param == 30)
        end)

        it('disposes of Earthbreaker before the journal a few seconds after the last kill', function()
            local w = load()
            w.tick()
            for index = 1, 3 do
                w.kill(mobBase + index)
            end

            w.tick(winDelayTicks + 2)
            assert(#opsTagged(w.rec, 'transition') == 0, 'the tenders alone do not complete the duty')
            w.kill(mobBase)
            w.tick()
            local first = #w.rec.ops + 1
            w.tick(winDelayTicks - 1)
            assert(#opsTagged(w.rec, 'transition') == 0, 'the win waits its delay')
            w.tick()
            assert(tagsFrom(w.rec, first) == 'attention,dispose,transition', tagsFrom(w.rec, first))
            local attention = opsTagged(w.rec, 'attention')[1]
            assert(attention.id == bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE and attention.param == questId)
            local dispose = opsTagged(w.rec, 'dispose')[1]
            assert(dispose.itemId == bahamut.item.EARTHBREAKER and dispose.package == bahamut.inventoryLocation.KEYITEMS and
                dispose.quantity == 1)
            local transition = opsTagged(w.rec, 'transition')[1]
            assert(transition.from == 30 and transition.to == 40 and transition.phase == 3 and transition.milestone == 'battle:won')
            -- The win wrote Prog 40, which the exit must not read as a replaced run.
            w.starter.prog = 40
            local exitFirst = #w.rec.ops + 1
            w.tick(exitDelayTicks - 1)
            assert(tagsFrom(w.rec, exitFirst) == '', 'the load out waits its delay, got ' .. tagsFrom(w.rec, exitFirst))
            w.tick()
            assert(tagsFrom(w.rec, exitFirst) == 'unbound,finished,eject', tagsFrom(w.rec, exitFirst))
            local eject = opsTagged(w.rec, 'eject')[1]
            assert(eject.x == exitSpot.x and eject.y == exitSpot.y and eject.z == exitSpot.z and eject.rot == exitSpot.rot,
                'the winner lands past the armed push circle')
            w.tick(5)
            assert(#opsTagged(w.rec, 'eject') == 1 and #opsTagged(w.rec, 'transition') == 1, 'the win runs once')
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

        it('ejects past the push circle on timeout and abort, and leaves a knockout in place', function()
            local function assertFailEject(rec, step)
                local ejects = opsTagged(rec, 'eject')
                assert(#ejects == 1, step .. ' ejects once')
                assert(ejects[1].x == exitSpot.x and ejects[1].y == exitSpot.y and ejects[1].z == exitSpot.z and
                    ejects[1].rot == exitSpot.rot, step .. ' lands past the push circle')
                assert(#opsTagged(rec, 'transition') == 0 and #opsTagged(rec, 'dispose') == 0, step .. ' earns nothing')
            end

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

            local ko = load()
            ko.tick(2)
            ko.starter.dead = true
            ko.tick(3)
            assert(#opsTagged(ko.rec, 'eject') == 0 and #opsTagged(ko.rec, 'finished') == 1,
                'a knockout releases the duty in place')
        end)
    end)
end)


describe('Appetite for Destruction walkthrough', function()
    local questId = bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION
    local prerequisite = bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR
    local progName = 'Quest[' .. questId .. ']Prog'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0g601'

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    local function start(withoutPrerequisite, level, mainSkill)
        local completed =
        {
            bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS,
            bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES,
            bahamut.quest.grandCompany.twinAdder.ADDERS_NEST_EGG,
            bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH,
        }
        if not withoutPrerequisite then completed[#completed + 1] = prerequisite end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.ADDERS_NEST,
                mainSkill = mainSkill or 3,
                level = level or 25,
                completed = completed,
                gmLevel = 3,
            })
        chat(p, '!setgc 2 127')
        chat(p, '!setgc 0 0')
        return p
    end

    local function moveTo(p, zone, x, y, z)
        assert(p.player:gotoZone(zone, x or 0.000, y or 0.000, z or 0.000))
        p.player:completeZoneIn()
    end

    local function talkTo(p, zone, name, privateAreaName)
        local actorId = p.app:scriptActorId(zone, name, privateAreaName, 0)
        assert(actorId ~= 0, name .. ' must have a production spawn')
        return p:trigger(actorId, 'talkDefault', 'talk'):expectSucceeded()
    end

    local function pushTo(p, zone, name)
        local actorId = p.app:scriptActorId(zone, name)
        assert(actorId ~= 0, name .. ' must have a production spawn')
        return p:trigger(actorId, 'pushDefault', 'push'):expectSucceeded()
    end

    local function officer(p)
        return talkTo(p, bahamut.zone.ADDERS_NEST, 'Serpent_Fulke')
    end

    local function accept(p)
        officer(p):expectDelegatedEvent('processEventStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 10)
    end

    local function clearWarpNotice(p, scene)
        local director = p:findDirector('AfterQuestWarpDirector')
        assert(director ~= 0, 'the warp must stage its retail notice director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded()
        if scene then
            p:expectDelegatedEvent(scene)
            p:advanceEvent():expectSucceeded()
        end

        p:expectEnd()
    end

    local function prepareBattle(p)
        moveTo(p, bahamut.zone.GRIDANIA_206, -327.300, 8.000, -1671.060)
        pushTo(p, bahamut.zone.GRIDANIA_206, 'Com0g6_Stillglade_Entry'):assertPrivateArea('PrivateAreaMasterPast', 0)
        p.player:completeZoneIn()
        talkTo(p, bahamut.zone.GRIDANIA_206, 'Com0g6_Lewin', 'PrivateAreaMasterPast'):expectDelegatedEvent('processEventLewin')
        p:advanceEvent():expectSucceeded():assertPublicArea()
        p.player:completeZoneIn()
        assert(p.player:getCharVar(progName) == 20)
    end

    local function enterBattle(p)
        moveTo(p, bahamut.zone.EAST_SHROUD, 1502.140, 20.818, -778.190)
        pushTo(p, bahamut.zone.EAST_SHROUD, 'Com0g6_Battle_Entry'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():assertPrivateArea('SimpleContentCom0g601', 1)
        local director = p:findDirector(directorPath)
        assert(director ~= 0, 'entry must create the retail director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
        p.player:completeZoneIn()
    end

    local function defeatTargets(p, beforeLastTarget)
        -- The first private instance slot uses the population's member band 110..112.
        local base = 1073741824 + bahamut.zone.EAST_SHROUD * 524288 + 0x40000 + 110
        p:tickContentUpdate():drain()
        for index = 0, 2 do
            if index == 2 and beforeLastTarget then beforeLastTarget() end

            assert(p.app:mobPosition(base + index) ~= nil, 'the duty must spawn its real combatants')
            p:damageMob(base + index, 999999)
            assert(p.app:mobAIState(base + index) == 'Dead')
        end

        p:tickContentUpdate():drain()
    end

    local function winBattle(p)
        enterBattle(p)
        defeatTargets(p)
        p:assertPublicArea():assertPhase(questId, 2)
        assert(p.player:getCharVar(progName) == 30)
        assert(p.player:getCharVar('Quest[' .. questId .. ']VictoryNoticePending') == 1)
        p.player:completeZoneIn()
    end

    local function readyToFinish()
        local p = start()
        accept(p)
        prepareBattle(p)
        winBattle(p)
        clearWarpNotice(p, 'processEventNq')
        moveTo(p, bahamut.zone.GRIDANIA_206, -327.300, 8.000, -1671.060)
        pushTo(p, bahamut.zone.GRIDANIA_206, 'Com0g6_Stillglade_Entry'):assertPrivateArea('PrivateAreaMasterPast', 0)
        p.player:completeZoneIn()
        assert(p.player:getCharVar(progName) == 30)
        return p
    end

    local function finalTalk(p)
        p:assertPrivateArea('PrivateAreaMasterPast', 0)
        return talkTo(p, bahamut.zone.GRIDANIA_206, 'Com0g6_Cid', 'PrivateAreaMasterPast'):expectDelegatedEvent('processEventClear')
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

    local function finish(p)
        finalTalk(p)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'settlement must grant EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'settlement must complete once')
        assert(messageCount(p, nil, 0x04, 25246) == 1, 'settlement must award the Serpent Seals once')
    end

    it('declares native EXP and 300 Serpent Seals', function()
        local quest = bahamut.test.msq.loadFixtureScript('scripts/quests/grand_company/twin_adder/06_Appetite_for_Destruction.lua')
        assert(quest.settlement == 'native')
        assert(quest.rewards['completion:event'].exp == 1891)
        assert(quest.rewards['completion:event'].seal_company == bahamut.grandCompany.TWIN_ADDER)
        assert(quest.rewards['completion:event'].seal_amount == 300)
        assert(quest.contentAreas.field.maxPartySize == 3)
        assert(bahamut.instance.lookup.SimpleContentCom0g601 == 'East_Shroud/Appetite_for_Destruction')
    end)

    it('refuses the offer without its catalog prerequisite', function()
        local p = start(true)
        officer(p):expectNoDelegatedEvent('processEventStart'):assertNoQuest(questId)
    end)

    it('refuses the offer below level 25', function()
        local p = start(false, 24)
        officer(p):expectNoDelegatedEvent('processEventStart'):assertNoQuest(questId)
    end)

    it('refuses the offer to another company', function()
        local p = start()
        chat(p, '!setgc 3 11')
        officer(p):expectNoDelegatedEvent('processEventStart'):assertNoQuest(questId)
    end)

    -- It Kills with Fire offers on the same officer to an enlisted level-30 member.
    it('offers Appetite for Destruction over It Kills with Fire to an enlisted member', function()
        local p = start(false, 30)
        chat(p, '!setgc 2 11')
        accept(p)
        p:assertNoQuest(bahamut.quest.grandCompany.twinAdder.IT_KILLS_WITH_FIRE_GRIDANIA)
    end)

    it('completes the full production NPC and private battle route', function()
        finish(readyToFinish())
    end)

    it('keeps the turn-in open at a full seal wallet', function()
        local p = readyToFinish()
        chat(p, '!addcurrency 1000202 9900')
        finalTalk(p)
        p:advanceEvent():expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 30, 'a refused wallet keeps the turn-in open')
        assert(messageCount(p, nil, 0x04, 25246) == 0, 'a refused wallet must not award seals')
        chat(p, '!delcurrency 1000202 300')
        finish(p)
    end)

    it('plays a pending victory notice only once', function()
        local p = start()
        accept(p)
        prepareBattle(p)
        winBattle(p)
        clearWarpNotice(p, 'processEventNq')
        assert(p.player:getCharVar('Quest[' .. questId .. ']VictoryNoticePending') == 0)
        clearWarpNotice(p)
        p:expectNoDelegatedEvent('processEventNq')
    end)

    it('ignores an unrelated warp notice at the victory step', function()
        local p = start()
        accept(p)
        prepareBattle(p)
        p.player:seedCharVar(progName, 30)
        p:seedDirector('AfterQuestWarpDirector')
        clearWarpNotice(p)
        p:expectNoDelegatedEvent('processEventNq')
        assert(not p.player:questFlag(questId, 0))
    end)

    it('leaves Stillglade when removed during Lewins scene', function()
        local p = start()
        accept(p)
        moveTo(p, bahamut.zone.GRIDANIA_206, -327.300, 8.000, -1671.060)
        pushTo(p, bahamut.zone.GRIDANIA_206, 'Com0g6_Stillglade_Entry'):assertPrivateArea('PrivateAreaMasterPast', 0)
        p.player:completeZoneIn()
        talkTo(p, bahamut.zone.GRIDANIA_206, 'Com0g6_Lewin', 'PrivateAreaMasterPast'):expectDelegatedEvent('processEventLewin')
        chat(p, '!quest remove ' .. questId)
        p:advanceEvent():expectSucceeded():assertNoQuest(questId):assertPublicArea()
    end)

    it('leaves Stillglade when removed during Cids scene', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!quest remove ' .. questId)
        p:advanceEvent():expectSucceeded():assertNoQuest(questId):assertPublicArea()
    end)

    it('grants only once on duplicate paying NPC talk', function()
        local p = readyToFinish()
        finish(p)
        p.player:completeZoneIn()
        moveTo(p, bahamut.zone.GRIDANIA_206)
        talkTo(p, bahamut.zone.GRIDANIA_206, 'Com0g6_Cid', 'PrivateAreaMasterPast'):expectNoDelegatedEvent('processEventClear'):assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('retries an interrupted final scene without another battle', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!release')
        p:assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 30)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    it('refuses a replacement run while the final scene is open', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 30)
        p:advanceEvent():expectSucceeded():assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 30)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('does not credit an old battle to a replacement quest', function()
        local p = start()
        accept(p)
        prepareBattle(p)
        enterBattle(p)
        defeatTargets(p, function()
            chat(p, '!quest remove ' .. questId)
            chat(p, '!quest add ' .. questId)
            p.player:seedCharVar(progName, 20)
        end)
        p:assertPublicArea():assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 20)
        assert(p.player:getCharVar('Quest[' .. questId .. ']Milestone:battle:won') == 0)
    end)
end)

describe('Their Finest Hour Earthbreaker', function()
    it('lowers only a living clay golem\'s attack and defense for 30 s per use, in range', function()
        dofile('scripts/enum/status_effect.lua')
        local quest = bahamut.test.msq.loadFixtureScript('scripts/quests/grand_company/twin_adder/05_Their_Finest_Hour.lua')
        local prefix = 'Quest[' .. quest.questId .. ']'
        local areaName = 'SimpleContentCom0g501'
        local prog = 30
        local hasItem = true
        local hp = 100
        local golemClass = 2208903
        local golemPos = { [0] = 1605.010, [1] = -0.067, [2] = 1281.280 }
        local statuses = {}
        local sent = {}
        local golem =
        {
            getHP = function() return hp end,
            getPos = function() return golemPos end,
            addStatusEffect = function(_, id, tier, magnitude, duration, tick)
                statuses[#statuses + 1] = { id = id, tier = tier, magnitude = magnitude, duration = duration, tick = tick }
            end,
        }
        local player =
        {
            getCharVar = function(self, name)
                if name == prefix .. 'Prog' then return prog end

                return 0
            end,
            getPrivateArea = function() return { name = areaName, type = 1 } end,
            getItemPackage = function()
                return { hasItem = function() return hasItem end }
            end,
            getPos = function() return { [0] = 1605.010, [1] = 0.125, [2] = 1275.280 } end,
            getActorInInstance = function(self, actorId)
                golem.actorClassId = actorId == 123 and golemClass or 2206211
                return golem
            end,
            sendGameMessage = function(_, _, id)
                sent[#sent + 1] = id
            end,
        }
        local oldGetWorldMaster = _G.getWorldMaster
        _G.getWorldMaster = function() return { actorId = 0x5FF80001 } end

        local function use(target)
            bahamut.itemUse.dispatch(player, bahamut.item.EARTHBREAKER, {}, { actorId = target })
        end

        local ok, err = pcall(function()
            use(456)
            assert(#statuses == 0, 'a golem tender is not Earthbreaker\'s target')
            use(123)
            use(123)
            assert(#statuses == 4, 'each use applies both debuffs again')
            for index, status in ipairs(statuses) do
                local wanted = index % 2 == 1 and bahamut.statusEffect.ATTACK_DOWN or bahamut.statusEffect.DEFENSE_DOWN
                assert(status.id == wanted and status.duration == 30 and status.magnitude == 100 and status.tick == 0,
                    'Earthbreaker applies Attack Down then Defense Down for 30 s')
            end

            golemPos = { [0] = 1605.010, [1] = -0.067, [2] = 1300.000 }
            use(123)
            assert(#statuses == 4 and #sent == 1 and sent[1] == bahamut.gameMessage.M32_TARGET_TOO_FAR_AWAY_32539,
                'an out-of-range use answers too far away and applies nothing')
            golemPos = { [0] = 1605.010, [1] = -0.067, [2] = 1281.280 }

            hp = 0
            use(123)
            hp = 100
            hasItem = false
            use(123)
            hasItem = true
            prog = 40
            use(123)
            prog = 30
            areaName = 'PrivateAreaMasterPast'
            use(123)
            assert(#statuses == 4, 'death, missing Earthbreaker, another step and another area must refuse the effect')
        end)
        _G.getWorldMaster = oldGetWorldMaster
        assert(ok, err)
    end)
end)
