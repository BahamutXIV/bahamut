-----------------------------------
-- Spec: Immortal Flames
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
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/enum/quest_text.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/data/company_field_posts.lua')

describe('Kindling a Flame walkthrough', function()
    local questId = bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME
    local prerequisite = bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES
    local milestone = 'Quest[' .. questId .. ']Milestone:completion:event'

    local function start(level, completed)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.HALL_OF_FLAMES,
                mainSkill = 3,
                level = level,
                completed = completed,
                gmLevel = 3,
            })
        p.aubrey = p.app:scriptActorId(bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
        assert(p.aubrey ~= 0, 'the production Aubrey spawn must exist')
        return p
    end

    local sealItem = 1000203
    local unranked = 'Company 0; ranks: Maelstrom 0, Adder 0, Flames 0.'
    local recruit = 'Company 0; ranks: Maelstrom 0, Adder 0, Flames 127.'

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
        return p:trigger(p.aubrey, 'talkDefault', 'talk'):expectSucceeded()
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

    -- The native settlement pays the seals, the EXP and the completion in one reply.
    local function assertPaidOnce(p)
        assert(sendCount(p, nil, 0x04, OBTAIN_ITEM) == 1, 'the seal grant must send one obtain line')
        assert(sendCount(p, 0x0139, 0x2E, EXP_EARNED) == 1, 'the EXP grant must send one earned line')
        assert(sendCount(p, nil, 0x04, QUEST_COMPLETE) == 1, 'completion must send one complete line')
    end

    it('declares the phase zero reward flag and Aubrey journal marker', function()
        local quest = bahamut.test.msq.loadFixtureScript(
            'scripts/quests/grand_company/immortal_flames/02_Kindling_a_Flame.lua')
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY)
        assert(quest.phases[0].enpcs[1].icon == bahamut.questIcon.PLATE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.kindlingAFlame.AUBREY)
        assert(bahamut.journalMarker.kindlingAFlame.AUBREY == 11170003)
        assert(quest.offers[1][bahamut.zone.HALL_OF_FLAMES].Flame_Aubrey.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        assert(quest.rewards['completion:event'].exp == 1100)
        assert(quest.rewards['completion:event'].seal_company == 3)
        assert(quest.rewards['completion:event'].seal_amount == 250)
    end)

    -- Aubrey offers Career Opportunities first; both Start events share one name.
    it('does not offer without Career Opportunities', function()
        local p = start(22, {})
        talk(p):expectDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(prerequisite):assertNoQuest(questId)
    end)

    it('does not offer below level 22', function()
        local p = start(21, { prerequisite })
        talk(p):expectNoDelegatedEvent('processEventAUBREYStart')
            :expectEventFn('eventTalkExclusive')
        p:assertNoQuest(questId)
    end)

    it('inducts the recruit and completes in one talk', function()
        local p = start(22, { prerequisite })
        assert(standing(p) == unranked)
        talk(p):expectDelegatedEvent('processEventAUBREYStart'):assertNoQuest(questId)
        -- The quest completes only after Final resumes.
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEventAUBREYFinal')
            :assertHasQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
        assert(standing(p) == recruit, 'acceptance must leave a recruit, not an enlisted member')
        -- Completion clears the quest's CharVars; native coverage checks the recorded milestone and rewards.
        assert(p.player:getCharVar(milestone) == 0)
        talk(p):expectNoDelegatedEvent('processEventAUBREYStart'):expectEventFn('eventTalkExclusive')
    end)

    -- The session drops a same-tuple talk while Aubrey's dialog is parked, so only
    -- the parked run answers the next reply.
    local function talkIgnored(p)
        talk(p):expectNoDelegatedEvent('processEventAUBREYStart')
            :expectNoDelegatedEvent('processEventAUBREYFinal')
        assert(#p.last.clientSends == 0, 'a talk under the parked dialog must send nothing')
    end

    it('ignores a repeated talk while Start is parked', function()
        local p = start(22, { prerequisite })
        talk(p):expectDelegatedEvent('processEventAUBREYStart')
        talkIgnored(p)
        p:assertNoQuest(questId)
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEventAUBREYFinal')
            :assertHasQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
        assert(standing(p) == recruit)
    end)

    it('ignores a repeated talk while Final is parked', function()
        local p = start(22, { prerequisite })
        talk(p):expectDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEventAUBREYFinal')
        talkIgnored(p)
        p:assertHasQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
        assert(standing(p) == recruit)
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('leaves no quest when Start answers ' .. answer, function()
            local p = start(22, { prerequisite })
            talk(p):expectDelegatedEvent('processEventAUBREYStart')
            p:advanceEvent(answer):expectSucceeded():expectEnd()
                :expectNoDelegatedEvent('processEventAUBREYFinal'):assertNoQuest(questId)
            assert(p.player:getCharVar(milestone) == 0)
        end)
    end

    it('retains a refused reward and retries without a second Start', function()
        local p = start(22, { prerequisite })
        chat(p, '!addcurrency ' .. sealItem .. ' 9800')
        talk(p):expectDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent(1):expectSucceeded():expectEnd()
            :expectNoDelegatedEvent('processEventAUBREYFinal')
            :assertHasQuest(questId):assertPhase(questId, 0)
            :assertQuestEnpc(questId, bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, bahamut.questIcon.PLATE)
            :expectQuestGraphic(p.aubrey, bahamut.questGraphic.COMPLETE)
        assert(p.player:getCharVar(milestone) == 0, 'refusal must not mark the reward as paid')
        assert(standing(p) == recruit, 'a refused reward must not undo induction')
        talk(p):expectEnd():expectNoDelegatedEvent('processEventAUBREYStart')
            :expectNoDelegatedEvent('processEventAUBREYFinal'):assertHasQuest(questId)
        chat(p, '!delcurrency ' .. sealItem .. ' 300')
        talk(p):expectNoDelegatedEvent('processEventAUBREYStart')
            :expectDelegatedEvent('processEventAUBREYFinal'):assertHasQuest(questId)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assertPaidOnce(p)
        talk(p):expectNoDelegatedEvent('processEventAUBREYStart')
            :expectNoDelegatedEvent('processEventAUBREYFinal'):expectEventFn('eventTalkExclusive')
    end)

    it('does not settle a run that replaced the one parked in Final', function()
        local p = start(22, { prerequisite })
        talk(p):expectDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEventAUBREYFinal')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p:assertHasQuest(questId)
        p:advanceEvent()
        assert(sendCount(p, nil, 0x04, OBTAIN_ITEM) == 0, 'the replaced run must not be paid')
        assert(sendCount(p, nil, 0x04, QUEST_COMPLETE) == 0, 'the replaced run must not complete')
        p:assertHasQuest(questId)
        assert(p.player:getCharVar(milestone) == 0)
    end)

    it('does not offer the quest to a member of another company', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 1 11')
        talk(p):expectNoDelegatedEvent('processEventAUBREYStart')
        p:assertNoQuest(questId)
    end)

    it('keeps the officer menu when no quest owns the talk', function()
        local p = start(22, { prerequisite, questId })
        talk(p):expectEventFn('eventTalkExclusive')
            :expectNoDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent():expectSucceeded():expectEventFn('eventTalkStepBreak')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
    end)
end)

describe('Career Opportunities walkthrough', function()
    local questId = bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES
    local kindlingQuestId = bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME
    local questPath = 'scripts/quests/grand_company/immortal_flames/01_Career_Opportunities.lua'
    local contentPath = 'scripts/instances/quests/Western_Thanalan/Career_Opportunities.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0u101'
    local contentName = 'SimpleContentCom0u101'
    local contentAreaType = 1
    local winSignal = 'com0u1FamiliarDefeated'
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

    -- Com0u1_Anole_Familiar in the first instance slot: content member 0x40000 + spawn id % 1000.
    local familiarActorId = 1073741824 + (bahamut.zone.WESTERN_THANALAN * 524288) + 0x40000 +
        (bahamut.battleNpcSpawn.WESTERN_THANALAN.ANOLE_FAMILIAR_1 % 1000)

    local function enterTrial()
        local p = start(bahamut.zone.WESTERN_THANALAN, 10)
        pushOn(p, bahamut.zone.WESTERN_THANALAN, 'Com0u1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent_020')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPrivateArea(contentName, contentAreaType)
        -- The trial has no curated spawn data; the familiar's catalog row spawns it at zone-in.
        local spawned = false
        for index = 1, #p.last.zoneInClientSends do
            local packet = p.last.zoneInClientSends[index]
            spawned = spawned or (packet.opcode == 0x00CA and packet.sourceId == familiarActorId)
        end

        assert(spawned, 'the zone-in must spawn Com0u1_Anole_Familiar with 0x00CA')
        return p
    end

    it('declares the native reward, the Letter handoff, the trial and the markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1760 and reward.gil == nil and reward.seal_amount == nil)
        assert(#reward.consume == 1 and reward.consume[1].itemId == bahamut.item.TAYLORS_LETTER and
            reward.consume[1].quantity == 1 and reward.consume[1].package == bahamut.inventoryLocation.KEYITEMS)
        assert(bahamut.item.TAYLORS_LETTER == 11000252)
        assert(quest.offers[1][bahamut.zone.HALL_OF_FLAMES].Flame_Aubrey.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.careerOpportunities.TAYLOR)
        assert(quest.phases[1].markers[1] == bahamut.journalMarker.careerOpportunities.URIANGER)
        local trigger = quest.phases[1].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == 'Com0u1_Urianger_Trigger')
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
        assert(quest.phases[2].markers[1] == bahamut.journalMarker.careerOpportunities.TAYLOR)
        assert(quest.phases[3].markers[1] == 11170003)
        assert(quest.phases[3].enpcs[1].icon == bahamut.questIcon.PLATE)
        local area = quest.contentAreas.familiar
        assert(area.content == contentName and area.actor == 'Com0u101' and
            area.contentZoneId == bahamut.zone.WESTERN_THANALAN and area.maxPartySize == 3)
        assert(bahamut.instance.lookup[contentName] == 'Western_Thanalan/Career_Opportunities')
        assert(bahamut.instance.outcomes[contentName].winSignal == winSignal)
        assert(bahamut.instance.outcomes[contentName].canFail == true)
    end)

    it('does not offer below level 22', function()
        local p = start(bahamut.zone.HALL_OF_FLAMES, nil, 21)
        talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
            :expectNoDelegatedEvent('processEventAUBREYStart'):expectEventFn('eventTalkExclusive')
        p:assertNoQuest(questId)
    end)

    it('does not offer to a member of another company', function()
        local p = start(bahamut.zone.HALL_OF_FLAMES, nil)
        p.last = p.player:sendChat('!setgc 1 11')
        p:expectSucceeded()
        talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey'):expectNoDelegatedEvent('processEventAUBREYStart')
        p:assertNoQuest(questId)
    end)

    it('accepts at Aubrey into Prog 0 at journal 0', function()
        local p = start(bahamut.zone.HALL_OF_FLAMES, nil)
        talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey'):expectDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0):assertNoQuest(kindlingQuestId)
        assert(progOf(p) == 0, 'acceptance holds Prog 0, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(questId, bahamut.enpcClass.TAYLOR, bahamut.questIcon.MAP)
    end)

    it('leaves no quest when Start is declined', function()
        local p = start(bahamut.zone.HALL_OF_FLAMES, nil)
        talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey'):expectDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    for _, prog in ipairs({ 0, 10, 20 }) do
        it('repeats Aubrey\'s reminder at Prog ' .. prog, function()
            local p = start(bahamut.zone.HALL_OF_FLAMES, prog)
            talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
                :expectDelegatedEvent('processEvent_000'):expectNoDelegatedEvent('processEvent_050')
                :expectNoDelegatedEvent('processEventAUBREYStart')
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == prog, 'the reminder holds the Prog, got ' .. tostring(progOf(p)))
        end)
    end

    it('repeats Taylor\'s reminder at Prog 10', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 10)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_010_1')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    it('sends the recruit from Taylor to Urianger', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 0)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_010')
            :expectNoDelegatedEvent('defaultTalkWithTaylor_001')
        p:advanceEvent():expectSucceeded()
        p:assertPhase(questId, 1)
        assert(progOf(p) == 10, 'the briefing moves the Prog to 10, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, 'Com0u1_Urianger_Trigger')
    end)

    -- The trial opens only from its own trigger, not from another class 1090008 trigger
    -- in the zone, such as the Burning Man docks entry.
    it('opens the trial only through its own trigger', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 10)
        p:trigger(actorIn(p, bahamut.zone.WESTERN_THANALAN, 'Com0u5_Battle_Entry'), 'pushDefault', 'push')
            :expectSucceeded():expectNoDelegatedEvent('contentsJoinAskInBasaClass')
        p:assertPublicArea()
        assert(progOf(p) == 10)
    end)

    it('does not arm or route the trigger outside Prog 10', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 20)
        p:assertPhase(questId, 2)
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Com0u1_Urianger_Trigger')
        p:trigger(actorIn(p, bahamut.zone.WESTERN_THANALAN, 'Com0u1_Urianger_Trigger'), 'pushDefault', 'push')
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
        local p = start(bahamut.zone.WESTERN_THANALAN, nil)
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

    it('stays in the open desert when the join ask is declined', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 10)
        pushOn(p, bahamut.zone.WESTERN_THANALAN, 'Com0u1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(0):expectSucceeded():expectNoDelegatedEvent('processEvent_020')
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPublicArea()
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
        p.last = p.player:updateEvent(directorId, 5)
        p:expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1, 'the win toasts the objectives once')
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 1)

        p:assertPhase(questId, 2)
        assert(progOf(p) == 20, 'the win moves the Prog to 20, got ' .. tostring(progOf(p)))
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPublicArea()
        p:assertQuestEnpc(questId, bahamut.enpcClass.TAYLOR, bahamut.questIcon.MAP)
        -- The return lands on the trigger, which Prog 20 no longer arms.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, 'Com0u1_Urianger_Trigger')
    end)

    -- Abandoning and re-adding during the entry scene must not send the replacement in.
    it('keeps a run replaced during the trial entry scene out of the trial', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 10)
        pushOn(p, bahamut.zone.WESTERN_THANALAN, 'Com0u1_Urianger_Trigger'):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent('processEvent_020')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPublicArea()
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
        assert(gameMessageCount(p, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0, 'the old run must not toast')
        assert(gameMessageCount(p, bahamut.gameMessage.UNBOUND_FROM_DUTY) == 0, 'the old run must not unbind')
    end)

    -- A familiar killed in the open world is not the trial's: nothing waits on its signal.
    it('ignores a win signal raised outside the trial', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 10)
        p:driveSignal(winSignal)
        p:assertPhase(questId, 1):assertZone(bahamut.zone.WESTERN_THANALAN):assertPublicArea()
        assert(progOf(p) == 10, 'a stray signal holds Prog 10, got ' .. tostring(progOf(p)))
    end)

    it('issues the Letter at Taylor once and moves to Prog 30', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 20)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the Letter should be announced once')
        p:assertPhase(questId, 3)
        assert(progOf(p) == 30, 'the Letter moves the Prog to 30, got ' .. tostring(progOf(p)))
        p:assertQuestEnpc(questId, bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, bahamut.questIcon.PLATE)

        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040_1')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held Letter is not issued again')
    end)

    -- Abandoning keeps the Letter, so a later run can reach Taylor already holding it.
    it('advances at Taylor without a second Letter when one is already held', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 20)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 30)

        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 20)
        -- A fresh run has no recorded milestone.
        p.player:seedCharVar('Quest[' .. questId .. ']Milestone:letter:granted', 0)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'a held Letter is not issued again')
        assert(progOf(p) == 30, 'a held Letter still moves the Prog to 30, got ' .. tostring(progOf(p)))
    end)

    -- Abandonment keeps key items natively, so the re-added run finds the Letter held.
    it('keeps the Letter across an abandon and advances without reissuing it', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 20)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'the Letter should be announced once')
        assert(progOf(p) == 30)

        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar('Quest[' .. questId .. ']Prog', 20)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'the held Letter is not issued again')
        assert(progOf(p) == 30, 'the held Letter still moves the Prog to 30, got ' .. tostring(progOf(p)))
    end)

    -- Closing a scene whose run was abandoned and re-added must leave the new run alone.
    it('leaves a run replaced during the Letter scene at Prog 0', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 20)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p:assertHasQuest(questId)
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'the replaced run must not issue the Letter')
        assert(progOf(p) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p)))
        p:assertPhase(questId, 0)

        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_010')
    end)

    it('reissues a missing Letter at Prog 30', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 30)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040_1')
        p:advanceEvent():expectSucceeded()
        assert(gameMessageCount(p, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 1, 'a missing Letter should be reissued')
        assert(progOf(p) == 30)
    end)

    it('refuses the report at Aubrey without the Letter', function()
        local p = start(bahamut.zone.HALL_OF_FLAMES, 30)
        talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
            :expectDelegatedEvent('processEvent_000'):expectNoDelegatedEvent('processEvent_050')
        p:advanceEvent():expectSucceeded()
        p:assertHasQuest(questId)
        assert(progOf(p) == 30)
    end)

    -- Native coverage checks the Letter removal and the stored EXP; this case
    -- checks the one settled reply and the hand-off to the next quest.
    it('settles at Aubrey with the Letter and opens Kindling a Flame', function()
        local p = start(bahamut.zone.WESTERN_THANALAN, 20)
        talkTo(p, bahamut.zone.WESTERN_THANALAN, 'Taylor'):expectDelegatedEvent('processEvent_040')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 30)

        assert(p.player:gotoZone(bahamut.zone.HALL_OF_FLAMES))
        talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey'):expectDelegatedEvent('processEvent_050')
        p:advanceEvent():expectSucceeded()
        p:assertNoQuest(questId)
        assert(gameMessageCount(p, questCompleteText) == 1, 'completion must send one complete line')
        assert(expEarnedCount(p) == 1, 'the EXP grant must send one earned line')

        talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey'):expectDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(kindlingQuestId):assertNoQuest(questId)
    end)

    describe('content script', function()
        local starterId = 0x100
        local familiarId = 0x4F000001
        local masterId = 0x5FF80001
        local contentName = 'SimpleContentCom0u101'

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
            assert(#w.rec.spawns == 1 and w.rec.spawns[1] == bahamut.battleNpcSpawn.WESTERN_THANALAN.ANOLE_FAMILIAR_1)
            assert(#w.rec.members == 3 and w.rec.members[1] == w.starter and w.rec.members[2] == w.director and
                w.rec.members[3] == w.familiar)
            assert(#opsTagged(w.rec, 'group') == 1)
            assert(opsTagged(w.rec, 'state')[1].state == bahamut.actorState.ACTIVE)

            w.tick(2)
            local messages = opsTagged(w.rec, 'msg')
            assert(#messages == 3 and messages[1].id == bahamut.gameMessage.BOUND_BY_DUTY and
                messages[2].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                messages[2].param == bahamut.displayName.ANOLE_FAMILIAR and messages[2].count == 1 and
                messages[3].id == bahamut.gameMessage.TIME_REMAINING and messages[3].param == 30)
            assert(#opsTagged(w.rec, 'engage') == 0, 'the familiar holds before the engage delay')

            w.tick(5)
            local engages = opsTagged(w.rec, 'engage')
            assert(#engages == 1 and engages[1].actor == familiarId and engages[1].target == starterId)
            messages = opsTagged(w.rec, 'msg')
            assert(#messages == 4, 'the entry lines are sent once, then the engage line')
            assert(messages[4].id == bahamut.gameMessage.MOB_ENGAGED and messages[4].localized == true and
                messages[4].param == bahamut.displayName.ANOLE_FAMILIAR, 'the engage line names the familiar')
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
            assert(eject.x == -1722.310 and eject.z == 102.220)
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

describe('By Fire Reborn official enlistment walkthrough', function()
    local questId = bahamut.quest.grandCompany.immortalFlames.BY_FIRE_REBORN
    local startEvent = 'processEventAubreyStart'
    local finishEvent = 'processEventAubreyEnd'
    local enlisted = 'Company 3; ranks: Maelstrom 0, Adder 0, Flames 11.'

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
                zoneId = bahamut.zone.HALL_OF_FLAMES,
                mainSkill = classId or 3,
                level = level or 25,
                completed = prerequisites(excluded),
                -- Quest 05 shares the officer's start event; hold it incomplete to isolate enlistment.
                quests = excluded == 111805 and { { id = excluded, phase = 1 } } or {},
                gmLevel = 3,
            })
        if excluded == 111805 then
            p.player:seedCharVar('Quest[' .. excluded .. ']Prog', 20)
            p:assertHasQuest(excluded):assertPhase(excluded, 1)
        end

        p.officer = p.app:scriptActorId(bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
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

    for _, missing in ipairs({ 111405, 111605, 111805, 111806 }) do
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

describe('Burning a Hole in One\'s Pocket walkthrough', function()
    local questId = bahamut.quest.grandCompany.immortalFlames.BURNING_A_HOLE_IN_ONES_POCKET
    local prerequisite = bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME
    local milestone = 'Quest[' .. questId .. ']Milestone:completion:event'
    local startEvent = 'processEventUSANZIStart'

    local function start(level, completed)
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.HALL_OF_FLAMES,
                mainSkill = 3,
                level = level,
                completed = completed,
                gmLevel = 3,
            })
        p.officer = p.app:scriptActorId(bahamut.zone.HALL_OF_FLAMES, 'Flame_Rahz')
        assert(p.officer ~= 0, 'the production Rahz spawn must exist')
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

    it('declares a seal-less EXP reward and the Rahz offer', function()
        local quest = bahamut.test.msq.loadFixtureScript(
            'scripts/quests/grand_company/immortal_flames/03_Burning_a_Hole_in_Ones_Pocket.lua')
        assert(quest.settlement == 'native')
        assert(quest.rewards['completion:event'].exp == 1100)
        assert(quest.rewards['completion:event'].seal_company == nil)
        assert(quest.rewards['completion:event'].seal_amount == nil)
        assert(quest.rewards['completion:event'].items == nil)
        assert(quest.phases == nil, 'the quest declares no journal marker or ENpc overlay')
        assert(quest.offers[1][bahamut.zone.HALL_OF_FLAMES].Flame_Rahz.onSpawnGraphic ==
            bahamut.questGraphic.AVAILABLE)
    end)

    -- Each case starts its own walkthrough player in its own test.
    for _, case in ipairs(
        {
            { name = 'without Kindling a Flame', level = 22, completed = {} },
            { name = 'below level 22',           level = 21, completed = { prerequisite } },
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

    it('offers the quest to an Immortal Flames member ahead of the shop', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 3 11')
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
        -- Kindling a Flame is not complete, so the quest is not offered.
        local p = start(22, {})
        chat(p, '!setgc 3 11')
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

    it('shows the offer icon on a streamed Rahz and clears it once the quest settles', function()
        local p = start(22, { prerequisite })
        p.player:seedStreamedActor(p.officer)
        -- Settlement queues a spawn-hook refresh, which this send list carries.
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        p:expectQuestGraphic(p.officer, bahamut.questGraphic.NONE)
    end)

    it('returns an Immortal Flames member to the shop after the quest completes', function()
        local p = start(22, { prerequisite })
        chat(p, '!setgc 3 11')
        talk(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
        talk(p):expectEventFn('eventTalkPreJoin'):expectNoDelegatedEvent(startEvent)
    end)
end)

describe('Arms Race walkthrough', function()
    local questId = bahamut.quest.grandCompany.immortalFlames.ARMS_RACE
    local questPath = 'scripts/quests/grand_company/immortal_flames/04_Arms_Race.lua'
    local contentPath = 'scripts/instances/quests/Eastern_Thanalan/Arms_Race.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0u401'
    local progName = 'Quest[' .. questId .. ']Prog'
    local entryName = 'Com0u4_Battle_Entry'
    local fieldPost = { x = 1152.500, y = 311.774, z = -952.160 }
    local docksEntryName = 'Com0u4_Docks_Entry'
    local docksPost = { x = -800.288, y = 8.000, z = 237.843 }
    local docksArea = 'PrivateAreaMasterPast'
    local docksType = 9
    local joinAsk = 'instanceAreaJoinAskInBasaClass'
    local contracts =
    {
        { actor = 'Gc_1001633', enpc = bahamut.enpcClass.BAMPONCET,   event = 'processEvent_020' },
        { actor = 'Gc_1001631', enpc = bahamut.enpcClass.RAAKA_MAAKA, event = 'processEvent_030' },
        { actor = 'Gc_1001632', enpc = bahamut.enpcClass.C_NDANYA,    event = 'processEvent_040' },
    }
    local journalByProg = { [10] = 0, [20] = 1, [40] = 3 }
    local bestiarius = bahamut.displayName.IMPERIAL_BESTIARIUS_3280017
    local triarius = bahamut.displayName.IMPERIAL_TRIARIUS_3280019
    local veles = bahamut.displayName.IMPERIAL_VELES_3280022
    -- Production wave members 100..104 in the first instance slot.
    local waveBase = 1073741824 + bahamut.zone.EASTERN_THANALAN * 524288 + 0x40000 + 100
    local waveMembers = { { 0, 1 }, { 2, 3 }, { 4 } }

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    local function start(level, withoutPrerequisite, prog)
        local completed =
        {
            bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES,
            bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME,
        }
        if not withoutPrerequisite then
            completed[#completed + 1] = bahamut.quest.grandCompany.immortalFlames.BURNING_A_HOLE_IN_ONES_POCKET
        end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.HALL_OF_FLAMES,
                mainSkill = 3,
                level = level or 22,
                completed = completed,
                quests = prog ~= nil and { { id = questId, phase = journalByProg[prog] } } or nil,
                gmLevel = 3,
            })
        chat(p, '!setgc 3 127')
        chat(p, '!setgc 0 0')
        if prog ~= nil then
            p.player:seedCharVar(progName, prog)
        end

        return p
    end

    local function talkTo(p, zone, name, privateAreaName, privateAreaType)
        local actorId = p.app:scriptActorId(zone, name, privateAreaName, privateAreaType)
        assert(actorId ~= 0, name .. ' must have a production spawn')
        return p:trigger(actorId, 'talkDefault', 'talk'):expectSucceeded()
    end

    local function moveTo(p, zone, x, y, z)
        assert(p.player:gotoZone(zone, x or 0.000, y or 0.000, z or 0.000))
        p.player:completeZoneIn()
    end

    local function officer(p)
        return talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
    end

    local function accept(p)
        officer(p):expectDelegatedEvent('processEventAUBREYStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 10)
    end

    local function pushEntry(p)
        moveTo(p, bahamut.zone.EASTERN_THANALAN, fieldPost.x, fieldPost.y, fieldPost.z)
        local entry = p.app:scriptActorId(bahamut.zone.EASTERN_THANALAN, entryName)
        assert(entry ~= 0, 'the field entry must be a production actor')
        return p:trigger(entry, 'pushDefault', 'push')
    end

    local function enterBattle(p)
        pushEntry(p):expectSucceeded():expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():assertPrivateArea('SimpleContentCom0u401', 1)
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
        p:assertQuestEnpc(questId, bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, bahamut.questIcon.MAP)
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

    local function reachContracts()
        local p = start()
        accept(p)
        winBattle(p)
        moveTo(p, bahamut.zone.HALL_OF_FLAMES)
        officer(p):expectDelegatedEvent('processEvent_010')
        p:advanceEvent():expectSucceeded():assertPhase(questId, 2)
        assert(p.player:getCharVar(progName) == 30)
        p:assertQuestEnpc(questId, bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, bahamut.questIcon.NONE)
        return p
    end

    local function moveToDocks(p)
        moveTo(p, bahamut.zone.LIMSA_LOMINSA_230, docksPost.x, docksPost.y, docksPost.z)
    end

    local function pushDocks(p)
        local entry = p.app:scriptActorId(bahamut.zone.LIMSA_LOMINSA_230, docksEntryName)
        assert(entry ~= 0, 'the docks entry must be a production actor')
        return p:trigger(entry, 'pushDefault', 'push')
    end

    local function enterDocks(p)
        pushDocks(p):expectSucceeded():expectDelegatedEvent(joinAsk)
        p:advanceEvent(1):expectSucceeded()
            :assertZone(bahamut.zone.LIMSA_LOMINSA_230):assertPrivateArea(docksArea, docksType)
        p.player:completeZoneIn()
    end

    local function readyToFinish()
        local p = reachContracts()
        moveToDocks(p)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, docksEntryName)
        for _, contract in ipairs(contracts) do
            assert(p.app:scriptActorId(bahamut.zone.LIMSA_LOMINSA_230, contract.actor) == 0,
                contract.actor .. ' must stand only inside the docks instance')
        end

        enterDocks(p)
        for index, contract in ipairs(contracts) do
            p:assertQuestEnpc(questId, contract.enpc, bahamut.questIcon.MAP)
            talkTo(p, bahamut.zone.LIMSA_LOMINSA_230, contract.actor, docksArea, docksType)
                :expectDelegatedEvent(contract.event)
            p:advanceEvent():expectSucceeded()
            p:assertQuestEnpc(questId, contract.enpc, bahamut.questIcon.NONE)
            if index < #contracts then
                assert(messageCount(p, nil, 0x04, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0,
                    'a partial set must not toast')
                p:assertPrivateArea(docksArea, docksType)
            end
        end

        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1,
            'the third contract toasts the objectives once')
        p:assertZone(bahamut.zone.LIMSA_LOMINSA_230):assertPublicArea():assertPhase(questId, 3)
        p.player:completeZoneIn()
        assert(p.player:getCharVar(progName) == 40)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.NONE, docksEntryName)
        p:assertQuestEnpc(questId, bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, bahamut.questIcon.PLATE)
        moveTo(p, bahamut.zone.HALL_OF_FLAMES)
        return p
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
        officer(p):expectDelegatedEvent('processEvent_050')
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
            :expectQuestGraphic(p.app:scriptActorId(bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey'),
                bahamut.questGraphic.NONE)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'settlement must grant EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'settlement must complete once')
    end

    it('declares native EXP, consumption and a party field battle', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1760)
        assert(#reward.consume == 3 and reward.consume[1].itemId == bahamut.item.WOOLVALE_ARMS_CONTRACT)
        assert(reward.consume[1].package == bahamut.inventoryLocation.KEYITEMS)
        assert(quest.contentAreas.field.maxPartySize == 3)
        assert(quest.contentAreas.field.actor == 'Com0u401')
        assert(bahamut.instance.lookup.SimpleContentCom0u401 == 'Eastern_Thanalan/Arms_Race')
        local trigger = quest.phases[0].enpcs[1]
        assert(trigger.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and trigger.uniqueId == entryName)
        assert(trigger.push == true and trigger.talk == false and trigger.icon == bahamut.questIcon.HIDE)
    end)

    it('refuses the offer without Burning a Hole in Ones Pocket', function()
        local p = start(22, true)
        officer(p):expectNoDelegatedEvent('processEventAUBREYStart'):assertNoQuest(questId)
    end)

    it('refuses the offer below level 22', function()
        local p = start(21)
        officer(p):expectNoDelegatedEvent('processEventAUBREYStart'):assertNoQuest(questId)
    end)

    it('refuses the offer for another company', function()
        local p = start()
        chat(p, '!setgc 2 11')
        officer(p):expectNoDelegatedEvent('processEventAUBREYStart'):assertNoQuest(questId)
    end)

    -- It Kills with Fire offers on the same officer to an enlisted level-30 member.
    it('offers Arms Race over It Kills with Fire to an enlisted member', function()
        local p = start(30)
        chat(p, '!setgc 3 11')
        accept(p)
        p:assertNoQuest(bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH)
    end)

    it('arms the hidden field trigger at Prog 10', function()
        local p = start()
        accept(p)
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
            p:assertZone(bahamut.zone.EASTERN_THANALAN):assertPublicArea()
            assert(p:findDirector(directorPath) == 0, 'a declined ask must not create the director')
            assert(p.player:getCharVar(progName) == 10)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        end)
    end

    -- The harness drives one character, so the party refusal is driven on the
    -- fixture's section handler with a mock that reports an oversized party.
    it('refuses an oversized party at the entry before the join ask', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local entry = quest.sections[2][bahamut.zone.EASTERN_THANALAN][entryName]
        assert(entry ~= nil and type(entry.onPush) == 'function', 'the Prog 10 section must push the field entry')
        local sent = {}
        local ended = 0
        local player =
        {
            getPos = function() return { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z } end,
            isDead = function() return false end,
            getPrivateArea = function() return nil end,
            getPartyEntrants = function() return nil, 'partyTooLarge' end,
            sendMessage = function(_, messageType, _, text)
                sent[#sent + 1] = { messageType = messageType, text = text }
            end,
            endEvent = function() ended = ended + 1 end,
            runEventFunction = function(_, name)
                error('an oversized party must not reach ' .. tostring(name))
            end,
        }
        entry.onPush(player, {}, {})
        assert(#sent == 1 and sent[1].messageType == bahamut.messageType.SYSTEM and
            sent[1].text == 'Your party is too large to enter this duty together.',
            'the refusal prints its system line once')
        assert(ended == 1, 'the refusal ends the push event once')
    end)

    it('completes the full production offer, waves and three-contract route', function()
        finish(readyToFinish())
    end)

    it('does not arm or route the docks entry at Prog 20', function()
        local p = start(22, false, 20)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, docksEntryName)
        moveToDocks(p)
        pushDocks(p):expectNoDelegatedEvent(joinAsk)
        p:assertPublicArea()
        assert(p.player:getCharVar(progName) == 20)
    end)

    for _, answer in ipairs({ 0, 2 }) do
        it('stays outside the docks instance when the join ask answers ' .. answer, function()
            local p = reachContracts()
            moveToDocks(p)
            pushDocks(p):expectSucceeded():expectDelegatedEvent(joinAsk)
            p:advanceEvent(answer):expectSucceeded()
            p:assertZone(bahamut.zone.LIMSA_LOMINSA_230):assertPublicArea()
            assert(p.player:getCharVar(progName) == 30)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, docksEntryName)
        end)
    end

    it('keeps the docks entry disarmed at Prog 40 with every contract', function()
        local p = readyToFinish()
        moveToDocks(p)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.NONE, docksEntryName)
        pushDocks(p):expectNoDelegatedEvent(joinAsk)
        p:assertPublicArea()
        assert(p.player:getCharVar(progName) == 40)
    end)

    -- A fresh character at Prog 40 holds no contract, the state a lost contract leaves. The native
    -- outcome refuses a run seeded at Prog 40, so settlement stays with the full-route cases.
    it('re-arms the docks entry while a contract is missing at Prog 40', function()
        local p = start(22, false, 40)
        moveToDocks(p)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, docksEntryName)
        enterDocks(p)
        for index, contract in ipairs(contracts) do
            talkTo(p, bahamut.zone.LIMSA_LOMINSA_230, contract.actor, docksArea, docksType)
                :expectDelegatedEvent(contract.event)
            p:advanceEvent():expectSucceeded()
            assert(messageCount(p, nil, 0x04, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 0,
                'a replacement must not toast again')
            if index < #contracts then
                p:assertPrivateArea(docksArea, docksType)
            end
        end

        p:assertZone(bahamut.zone.LIMSA_LOMINSA_230):assertPublicArea()
        p.player:completeZoneIn()
        assert(p.player:getCharVar(progName) == 40)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.NONE, docksEntryName)
    end)

    it('prints the retail duty lines in order across the three waves', function()
        local p = start()
        accept(p)
        enterBattle(p)

        p:tickContentUpdate():drain()
        local lines = expectDutyLines(p,
            {
                { bahamut.gameMessage.BOUND_BY_DUTY },
                { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP },
                { bahamut.gameMessage.TIME_REMAINING },
                { bahamut.gameMessage.MOB_GROUP_ENGAGED,     bestiarius },
            }, 'entry')
        assert(lineCount(lines, bahamut.gameMessage.MOB_GROUP_ENGAGED) == 1, 'wave 1 engages once')

        killWave(p, waveMembers[1])
        p:tickContentUpdate():drain()
        lines = expectDutyLines(p,
            {
                { bahamut.gameMessage.MOB_GROUP_DEFEATED,    bestiarius },
                { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP },
            }, 'wave 1 cleared')
        assert(lineCount(lines, bahamut.gameMessage.MOB_GROUP_ENGAGED) == 0, 'wave 2 does not engage on its spawn tick')

        p:tickContentUpdate():drain()
        lines = expectDutyLines(p, { { bahamut.gameMessage.MOB_GROUP_ENGAGED, triarius } }, 'wave 2')
        assert(lineCount(lines, bahamut.gameMessage.MOB_GROUP_ENGAGED) == 1, 'wave 2 engages once')

        killWave(p, waveMembers[2])
        p:tickContentUpdate():drain()
        expectDutyLines(p,
            {
                { bahamut.gameMessage.MOB_GROUP_DEFEATED,    triarius },
                { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP },
            }, 'wave 2 cleared')

        p:tickContentUpdate():drain()
        lines = expectDutyLines(p, { { bahamut.gameMessage.MOB_ENGAGED, veles } }, 'wave 3')
        assert(lineCount(lines, bahamut.gameMessage.MOB_GROUP_ENGAGED) == 0, 'the veles is not a group')

        killWave(p, waveMembers[3])
        p:tickContentUpdate():drain()
        lines = expectDutyLines(p,
            {
                { bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE },
                { bahamut.gameMessage.UNBOUND_FROM_DUTY },
            }, 'win')
        assert(lineCount(lines, bahamut.gameMessage.MOB_GROUP_DEFEATED) == 0 and
            lineCount(lines, bahamut.gameMessage.MOB_DEFEATED) == 0, 'the last wave goes straight to the toast')
        p:assertPublicArea():assertPhase(questId, 1)
        assert(p.player:getCharVar(progName) == 20)
    end)

    it('grants only once on duplicate officer talk', function()
        local p = readyToFinish()
        finish(p)
        officer(p):expectNoDelegatedEvent('processEvent_050'):assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('retries an interrupted Clear scene without replaying the battle', function()
        local p = readyToFinish()
        officer(p):expectDelegatedEvent('processEvent_050')
        chat(p, '!release')
        p:assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 40)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    it('does not settle a run replaced during Clear', function()
        local p = readyToFinish()
        officer(p):expectDelegatedEvent('processEvent_050')
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 40)
        p:advanceEvent():expectSucceeded():assertHasQuest(questId)
        assert(p.player:getCharVar(progName) == 40, 'the replacement at the same step must not settle')
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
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
        local contentName = 'SimpleContentCom0u401'
        local spawnIds = bahamut.battleNpcSpawn.EASTERN_THANALAN

        -- One module load per case; the mocks record every send, warp and transition.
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
                        }, { __index = bahamut }),
                }, { __index = _G })

            local chunk, err = loadfile(contentPath)
            assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()

            local questRun = { isValid = function() return true end }
            questRun.transition = function(_, change)
                rec.ops[#rec.ops + 1] =
                { tag = 'transition', from = change.prog.from, to = change.prog.to, milestone = change.milestone }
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

        it('prints the duty lines in retail order across the three waves', function()
            local w = load()
            assert(#w.rec.spawns == 2 and w.rec.spawns[1] == spawnIds.IMPERIAL_FUNDITOR_1 and
                w.rec.spawns[2] == spawnIds.IMPERIAL_BESTIARIUS_1)

            w.tick()
            local seen = expectLines(w.rec, 0,
                {
                    { tag = 'msg',    id = bahamut.gameMessage.BOUND_BY_DUTY },
                    { tag = 'msg',    id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = bestiarius,    count = 2 },
                    { tag = 'msg',    id = bahamut.gameMessage.TIME_REMAINING,         param = 30 },
                    { tag = 'msgLoc', id = bahamut.gameMessage.MOB_GROUP_ENGAGED,      displayId = bestiarius },
                }, 'entry')
            assert(#opsTagged(w.rec, 'engage') == 2, 'both wave 1 members engage the owner')
            w.tick()
            seen = expectLines(w.rec, seen, {}, 'wave 1 holds')

            w.kill(mobBase)
            w.kill(mobBase + 1)
            w.tick()
            seen = expectLines(w.rec, seen,
                {
                    { tag = 'msgLoc', id = bahamut.gameMessage.MOB_GROUP_DEFEATED,     displayId = bestiarius },
                    { tag = 'msg',    id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = triarius,      count = 2 },
                }, 'wave 1 cleared')
            assert(#w.rec.spawns == 4 and w.rec.spawns[3] == spawnIds.IMPERIAL_TRIARIUS_1 and
                w.rec.spawns[4] == spawnIds.IMPERIAL_SPECULATOR_1)
            w.tick()
            seen = expectLines(w.rec, seen,
                { { tag = 'msgLoc', id = bahamut.gameMessage.MOB_GROUP_ENGAGED, displayId = triarius } }, 'wave 2')

            w.kill(mobBase + 2)
            w.kill(mobBase + 3)
            w.tick()
            seen = expectLines(w.rec, seen,
                {
                    { tag = 'msgLoc', id = bahamut.gameMessage.MOB_GROUP_DEFEATED,     displayId = triarius },
                    { tag = 'msg',    id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = veles,       count = 1 },
                }, 'wave 2 cleared')
            assert(#w.rec.spawns == 5 and w.rec.spawns[5] == spawnIds.IMPERIAL_VELES_1)
            w.tick()
            seen = expectLines(w.rec, seen,
                { { tag = 'msgLoc', id = bahamut.gameMessage.MOB_ENGAGED, displayId = veles } }, 'wave 3')

            w.kill(mobBase + 4)
            w.tick()
            expectLines(w.rec, seen,
                {
                    { tag = 'attention', id = bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, param = questId },
                    { tag = 'msg',       id = bahamut.gameMessage.UNBOUND_FROM_DUTY },
                }, 'win')
            local transitions = opsTagged(w.rec, 'transition')
            assert(#transitions == 1 and transitions[1].from == 10 and transitions[1].to == 20 and
                transitions[1].milestone == 'battle:won')
            local ejects = opsTagged(w.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == fieldPost.x and ejects[1].z == fieldPost.z,
                'the win leaves the player at the post')
            assert(#opsTagged(w.rec, 'finished') == 1)
            w.tick(3)
            assert(#opsTagged(w.rec, 'finished') == 1 and unboundCount(w.rec) == 1, 'a finished run stays quiet')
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
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#opsTagged(w.rec, 'finished') == 0)
            w.tick()
            local ejects = opsTagged(w.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == 1152.500 and ejects[1].z == -940.160 and ejects[1].rot == 3.142,
                'the timeout ejects past the entry circle')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'transition') == 0 and unboundCount(w.rec) == 1)

            local aborted = load()
            aborted.tick()
            aborted.content.onAbort(aborted.starter, aborted.area)
            aborted.content.onAbort(aborted.starter, aborted.area)
            ejects = opsTagged(aborted.rec, 'eject')
            assert(#ejects == 1 and ejects[1].z == -940.160 and unboundCount(aborted.rec) == 1,
                'an abort ejects once to the same point')

            local ko = load()
            ko.tick(2)
            ko.starter.dead = true
            ko.tick(3)
            assert(#opsTagged(ko.rec, 'eject') == 0 and #opsTagged(ko.rec, 'finished') == 1 and
                unboundCount(ko.rec) == 1, 'a knockout releases the duty in place')
        end)
    end)
end)


describe('Burning Man walkthrough', function()
    local questId = bahamut.quest.grandCompany.immortalFlames.BURNING_MAN
    local prerequisite = bahamut.quest.grandCompany.immortalFlames.ARMS_RACE
    local questPath = 'scripts/quests/grand_company/immortal_flames/05_Burning_Man.lua'
    local contentPath = 'scripts/instances/quests/Western_Thanalan/Burning_Man.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0u501'
    local progName = 'Quest[' .. questId .. ']Prog'
    local entryName = 'Com0u5_Battle_Entry'
    local promenadeName = 'Com0u5_Royal_Promenade'
    local dockThancred = 'Com0u5_Thancred_Dock'
    local dockUrianger = 'Com0u5_Urianger_Dock'
    local fieldPost = { x = -2166.420, y = 14.394, z = -426.450 }
    local promenadePost = { x = -105.300, y = 222.010, z = 194.830 }
    local pastArea = 'PrivateAreaMasterPast'
    local docksType = 6
    local promenadeType = 12
    local joinAsk = 'instanceAreaJoinAskInBasaClass'
    local journalByProg = { [10] = 0, [20] = 1, [25] = 1, [30] = 2, [40] = 3, [50] = 4 }
    local marauder = bahamut.displayName.MAELSTROM_MARAUDER
    -- The engine projects every journal write as this line.
    local JOURNAL_UPDATED = 25116
    local OBTAIN_ITEM = 25246
    -- Production members 110..113 in the first instance slot.
    local targetBase = 1073741824 + bahamut.zone.WESTERN_THANALAN * 524288 + 0x40000 + 110

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    local function start(options)
        options = options or {}
        local completed =
        {
            bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES,
            bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME,
            bahamut.quest.grandCompany.immortalFlames.BURNING_A_HOLE_IN_ONES_POCKET,
        }
        if not options.withoutPrerequisite then completed[#completed + 1] = prerequisite end

        for _, id in ipairs(options.completed or {}) do completed[#completed + 1] = id end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = options.zoneId or bahamut.zone.HALL_OF_FLAMES,
                privateArea = options.privateArea,
                privateAreaType = options.privateAreaType,
                mainSkill = options.mainSkill or 3,
                level = options.level or 25,
                completed = completed,
                quests = options.prog ~= nil and { { id = questId, phase = journalByProg[options.prog] } } or nil,
                gmLevel = 3,
            })
        chat(p, '!setgc 3 127')
        chat(p, '!setgc 0 0')
        if options.prog ~= nil then
            p.player:seedCharVar(progName, options.prog)
        end

        p.aubrey = p.app:scriptActorId(bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
        assert(p.aubrey ~= 0, 'the production Aubrey spawn must exist')
        return p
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

    local function talkAtDocks(p, name)
        return talkTo(p, bahamut.zone.WESTERN_THANALAN, name, pastArea, docksType)
    end

    local function talkAtPromenade(p, name)
        return talkTo(p, bahamut.zone.ULDAH_209, name, pastArea, promenadeType)
    end

    local function officer(p)
        return talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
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

    -- The 0x0130 payload frames the event name as tag 0x02, bytes, NUL; the next
    -- parameter is the delegated number (src/common/protocol/game/support/lua_params.h).
    local function delegatedNumber(p, name)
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
                        local tag = payload[at + #name + 2]
                        local value = at + #name + 3
                        if tag == 0x00 or tag == 0x01 then
                            return ((payload[value] * 0x100 + payload[value + 1]) * 0x100 + payload[value + 2]) * 0x100 +
                                payload[value + 3]
                        elseif tag == 0x0C then
                            return payload[value]
                        elseif tag == 0x1B then
                            return payload[value] * 0x100 + payload[value + 1]
                        end

                        error(name .. ' must carry a numeric argument, got tag ' .. tostring(tag))
                    end
                end
            end
        end

        error(name .. ' was not delegated')
    end

    local function accept(p)
        officer(p):expectDelegatedEvent('processEventAubreyStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(progOf(p) == 10)
    end

    local function clearWarpNotice(p)
        local director = p:findDirector('AfterQuestWarpDirector')
        assert(director ~= 0, 'the warp must stage its retail notice director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
    end

    local function moveToDocks(p)
        moveTo(p, bahamut.zone.WESTERN_THANALAN, fieldPost.x, fieldPost.y, fieldPost.z)
    end

    local function enterBattle(p)
        moveToDocks(p)
        pushTo(p, bahamut.zone.WESTERN_THANALAN, entryName):expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():assertPrivateArea('SimpleContentCom0u501', 1)
        local director = p:findDirector(directorPath)
        assert(director ~= 0, 'entry must create the retail director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
        p.player:completeZoneIn()
    end

    local function defeatTargets(p, beforeLastTarget)
        p:tickContentUpdate():drain()
        for index = 0, 3 do
            if index == 3 and beforeLastTarget then beforeLastTarget() end

            assert(p.app:mobPosition(targetBase + index) ~= nil, 'the duty must spawn its real combatants')
            p:damageMob(targetBase + index, 999999)
            assert(p.app:mobAIState(targetBase + index) == 'Dead')
        end

        p:tickContentUpdate():drain()
    end

    local function winBattle(p)
        enterBattle(p)
        defeatTargets(p)
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPrivateArea(pastArea, docksType):assertPhase(questId, 1)
        assert(progOf(p) == 20, 'only the cleared ambush earns the battle receipt')
        p.player:completeZoneIn()
    end

    local function briefedByThancred(p)
        talkAtDocks(p, 'Com0u5_Thancred_Dock'):expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(progOf(p) == 25)
    end

    local function reachReport()
        local p = start()
        accept(p)
        winBattle(p)
        briefedByThancred(p)
        talkAtDocks(p, 'Com0u5_Urianger_Dock'):expectDelegatedEvent('processEvent015')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPublicArea():assertPhase(questId, 2)
        p.player:completeZoneIn()
        assert(progOf(p) == 30)
        return p
    end

    local function reachPromenade()
        local p = reachReport()
        moveTo(p, bahamut.zone.HALL_OF_FLAMES)
        officer(p):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd():assertPhase(questId, 3)
        assert(progOf(p) == 40)
        return p
    end

    local function readyToFinish()
        local p = reachPromenade()
        moveTo(p, bahamut.zone.ULDAH_209, promenadePost.x, promenadePost.y, promenadePost.z)
        pushTo(p, bahamut.zone.ULDAH_209, promenadeName):expectDelegatedEvent('processEvent025')
        p:advanceEvent():expectSucceeded()
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(pastArea, promenadeType)
        p.player:completeZoneIn()
        clearWarpNotice(p)
        assert(progOf(p) == 50)
        p:assertPhase(questId, 4)
        return p
    end

    local function finalTalk(p)
        return talkAtPromenade(p, 'Com0u5_Thancred_Final'):expectDelegatedEvent('processEvent030')
    end

    local function finish(p)
        finalTalk(p)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'settlement must grant EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'settlement must complete once')
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 1, 'settlement must award the Flame Seals once')
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea()
    end

    it('declares native EXP, 300 Flame Seals and no key items', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1891)
        assert(reward.seal_company == bahamut.grandCompany.IMMORTAL_FLAMES and reward.seal_amount == 300)
        assert(reward.consume == nil and reward.items == nil, 'Burning Man hands over no key item')
        assert(rawget(quest, 'flags') == nil)
        assert(quest.contentAreas.field.maxPartySize == 3)
        assert(bahamut.instance.lookup.SimpleContentCom0u501 == 'Western_Thanalan/Burning_Man')
        for _, case in ipairs({ { 0, entryName }, { 1, entryName }, { 3, promenadeName }, { 4, promenadeName } }) do
            local found = false
            for _, row in ipairs(quest.phases[case[1]].enpcs) do
                if type(row) == 'table' and row.uniqueId == case[2] then
                    assert(row.enpc == bahamut.enpcClass.OBJECTIVE_TRIGGER and row.icon == bahamut.questIcon.HIDE)
                    assert(row.push == true and row.talk == false)
                    found = true
                end
            end

            assert(found, 'phase ' .. case[1] .. ' must arm ' .. case[2])
        end
    end)

    it('refuses the offer without its catalog prerequisite', function()
        local p = start({ withoutPrerequisite = true })
        officer(p):expectNoDelegatedEvent('processEventAubreyStart'):assertNoQuest(questId)
    end)

    it('refuses the offer below level 25', function()
        local p = start({ level = 24 })
        officer(p):expectNoDelegatedEvent('processEventAubreyStart'):assertNoQuest(questId)
    end)

    it('refuses the offer to a Disciple of the Hand', function()
        local p = start({ mainSkill = 29 })
        officer(p):expectNoDelegatedEvent('processEventAubreyStart'):assertNoQuest(questId)
    end)

    it('refuses the offer to another company', function()
        local p = start()
        chat(p, '!setgc 1 11')
        officer(p):expectNoDelegatedEvent('processEventAubreyStart'):assertNoQuest(questId)
    end)

    -- It Kills with Fire offers on the same officer to an enlisted level-30 member.
    it('offers Burning Man over It Kills with Fire to an enlisted member', function()
        local p = start({ level = 30 })
        chat(p, '!setgc 3 11')
        accept(p)
        p:assertNoQuest(bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH)
    end)

    -- Aubrey has no Burning Man section at Prog 20, so It Kills with Fire can be taken mid-quest.
    it('keeps Aubrey\'s report over a held It Kills with Fire', function()
        local p = start({ level = 30, prog = 20 })
        chat(p, '!setgc 3 11')
        officer(p):expectDelegatedEvent('processEventAubreyStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH)
        p.player:seedCharVar(progName, 30)
        officer(p):expectDelegatedEvent('processEvent020')
    end)

    it('clears Aubrey\'s offer mark and arms the hidden docks trigger on accept', function()
        local p = start()
        -- The overlay only reaches a session whose zone-in completed, as a live one has.
        p.player:completeZoneIn()
        officer(p):expectDelegatedEvent('processEventAubreyStart')
        p:advanceEvent(1):expectSucceeded():expectQuestGraphic(p.aubrey, bahamut.questGraphic.NONE)
        p:assertQuestEnpc(questId, bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, bahamut.questIcon.NONE)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, promenadeName)
    end)

    it('repeats Aubrey\'s reminder at Prog 10', function()
        local p = start()
        accept(p)
        officer(p):expectDelegatedEvent('processEvent000_2'):expectNoDelegatedEvent('processEventAubreyStart')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    -- The harness drives one character, so the party refusal is driven on the
    -- fixture's section handler with a mock that reports an oversized party.
    it('refuses an oversized party at the entry before the join ask', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local entry = quest.sections[2][bahamut.zone.WESTERN_THANALAN][entryName]
        assert(entry ~= nil and type(entry.onPush) == 'function', 'the Prog 10 section must push the field entry')
        local sent = {}
        local ended = 0
        local player =
        {
            getPos = function() return { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z } end,
            isDead = function() return false end,
            getPrivateArea = function() return nil end,
            getPartyEntrants = function() return nil, 'partyTooLarge' end,
            sendMessage = function(_, messageType, _, text)
                sent[#sent + 1] = { messageType = messageType, text = text }
            end,
            endEvent = function() ended = ended + 1 end,
            runEventFunction = function(_, name)
                error('an oversized party must not reach ' .. tostring(name))
            end,
        }
        entry.onPush(player, {}, {})
        assert(#sent == 1 and sent[1].messageType == bahamut.messageType.SYSTEM and
            sent[1].text == 'Your party is too large to enter this duty together.',
            'the refusal prints its system line once')
        assert(ended == 1, 'the refusal ends the push event once')
    end)

    -- The harness exposes no player position, so the address warp is read off the fixture's section handler.
    it('lands Raubahn\'s address beside Thancred in the Promenade instance', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local push
        for _, section in ipairs(quest.sections) do
            if section.check(nil, 40) then
                push = section[bahamut.zone.ULDAH_209][promenadeName].onPush
            end
        end

        assert(type(push) == 'function', 'the Prog 40 section must push the Promenade trigger')
        quest.getProg = function() return 40 end
        quest.transition = function() return 'applied' end
        quest.kickNoticeDirector = function() end
        local warps = {}
        local player =
        {
            endEvent = function() end,
            getQuest = function() return { updateENpcs = function() end } end,
        }
        local oldCallClientFunction = _G.callClientFunction
        local oldGetWorldManager = _G.getWorldManager
        _G.callClientFunction = function() end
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
        assert(#warps == 1, 'the address warps once')
        local warp = warps[1]
        assert(warp.name == pastArea and warp.level == promenadeType)
        assert(math.abs(warp.x - -110.319) < 0.001 and math.abs(warp.y - 224.000) < 0.001 and
            math.abs(warp.z - 212.385) < 0.001 and math.abs(warp.rot - -0.253) < 0.001,
            'the address lands at (-110.319, 224.000, 212.385) facing -0.253')
    end)

    it('opens the ambush with bound, objective and the marauder\'s taunt', function()
        local p = start()
        accept(p)
        enterBattle(p)
        p:tickContentUpdate():drain()
        local lines = dutyLines(p)
        local order = {}
        for index, line in ipairs(lines) do
            if line.textId == bahamut.gameMessage.BOUND_BY_DUTY then
                order.bound = order.bound or index
            elseif line.textId == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP then
                order.objective = order.objective or index
            elseif line.textId == bahamut.questText.burningMan.AMBUSH_TAUNT and line.displayId == marauder then
                order.taunt = order.taunt or index
            end
        end

        assert(lineCount(lines, bahamut.gameMessage.BOUND_BY_DUTY) == 1, 'the duty binds once')
        assert(lineCount(lines, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP) == 1, 'the objective prints once')
        assert(lineCount(lines, bahamut.questText.burningMan.AMBUSH_TAUNT, marauder) == 1,
            'the Maelstrom marauder taunts once')
        assert(order.bound < order.objective and order.objective < order.taunt, 'bound -> objective -> taunt')
        assert(lineCount(lines, bahamut.gameMessage.TIME_REMAINING) == 0, 'the time line follows a few seconds later')
    end)

    it('lands the victory in the docks instance without any key item', function()
        local p = start()
        accept(p)
        for _, name in ipairs({ 'Com0u5_Thancred_Dock', 'Com0u5_Urianger_Dock' }) do
            assert(p.app:scriptActorId(bahamut.zone.WESTERN_THANALAN, name) == 0,
                name .. ' must stand only inside the docks instance')
        end

        enterBattle(p)
        defeatTargets(p)
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1, 'the win toasts once')
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.OBTAIN_KEY_ITEM) == 0, 'the win hands over nothing')
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPrivateArea(pastArea, docksType):assertPhase(questId, 1)
        assert(progOf(p) == 20)
        p.player:completeZoneIn()
        p:assertQuestEnpc(questId, bahamut.enpcClass.THANCRED_DOCK, bahamut.questIcon.MAP, dockThancred)
        p:assertQuestEnpc(questId, bahamut.enpcClass.URIANGER_1060009, bahamut.questIcon.NONE, dockUrianger)
    end)

    it('holds Urianger until Thancred has spoken', function()
        local p = start()
        accept(p)
        winBattle(p)
        talkAtDocks(p, 'Com0u5_Urianger_Dock'):expectDelegatedEvent('processEvent010_3')
            :expectNoDelegatedEvent('processEvent015')
        p:advanceEvent():expectSucceeded():assertPrivateArea(pastArea, docksType)
        assert(progOf(p) == 20, 'the teaser must not advance')
    end)

    it('hides the Thancred step inside journal phase 1', function()
        local p = start()
        accept(p)
        winBattle(p)
        talkAtDocks(p, 'Com0u5_Thancred_Dock'):expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded():expectEnd():assertPhase(questId, 1)
        assert(progOf(p) == 25)
        assert(messageCount(p, nil, 0x04, JOURNAL_UPDATED) == 0, 'the hidden step writes no journal line')
        p:assertQuestEnpc(questId, bahamut.enpcClass.THANCRED_DOCK, bahamut.questIcon.NONE, dockThancred)
        p:assertQuestEnpc(questId, bahamut.enpcClass.URIANGER_1060009, bahamut.questIcon.MAP, dockUrianger)
        -- No class-wide row, so the Com0l5 and Com0g5 Urianger placements stay unmarked.
        p:assertQuestEnpc(questId, bahamut.enpcClass.URIANGER_1060009, -1)
        talkAtDocks(p, 'Com0u5_Thancred_Dock'):expectDelegatedEvent('processEvent010_2')
            :expectNoDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 25)
    end)

    it('plays the dock bystander lines in the instance at Prog 20 and 25', function()
        local p = start()
        accept(p)
        winBattle(p)
        local bystanders =
        {
            { 'Com0u5_Taylor',         'processEvent010_4' },
            { 'Com0u5_Spiraling_Path', 'processEvent010_5' },
            { 'Com0u5_Walhbert',       'processEvent010_6' },
        }
        for _, prog in ipairs({ 20, 25 }) do
            if prog == 25 then briefedByThancred(p) end

            for _, bystander in ipairs(bystanders) do
                talkAtDocks(p, bystander[1]):expectDelegatedEvent(bystander[2])
                p:advanceEvent():expectSucceeded()
                assert(progOf(p) == prog, bystander[1] .. ' must hold Prog ' .. prog)
            end
        end
    end)

    it('returns to the public docks after Urianger and marks Aubrey\'s report', function()
        local p = reachReport()
        p:assertQuestEnpc(questId, bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, bahamut.questIcon.MAP)
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, entryName)
        pushTo(p, bahamut.zone.WESTERN_THANALAN, entryName):expectNoDelegatedEvent(joinAsk)
            :expectNoDelegatedEvent('contentsJoinAskInBasaClass')
        p:assertPublicArea()
        assert(progOf(p) == 30)
    end)

    it('plays the public bystander lines at Prog 30', function()
        local p = reachReport()
        for _, bystander in ipairs(
            {
                { 'Taylor',         'processEvent015_2' },
                { 'Spiraling path', 'processEvent015_3' },
                { 'Walhbert',       'processEvent015_4' },
            }) do
            talkTo(p, bahamut.zone.WESTERN_THANALAN, bystander[1]):expectDelegatedEvent(bystander[2])
            p:advanceEvent():expectSucceeded()
            assert(progOf(p) == 30)
        end
    end)

    it('repeats Aubrey\'s reminders after the report and after the address', function()
        local p = reachPromenade()
        p:assertQuestEnpc(questId, bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, bahamut.questIcon.NONE)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, promenadeName)
        officer(p):expectDelegatedEvent('processEvent020_2'):expectNoDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 40)

        moveTo(p, bahamut.zone.ULDAH_209, promenadePost.x, promenadePost.y, promenadePost.z)
        pushTo(p, bahamut.zone.ULDAH_209, promenadeName):expectDelegatedEvent('processEvent025')
        p:advanceEvent():expectSucceeded()
        p.player:completeZoneIn()
        clearWarpNotice(p)
        moveTo(p, bahamut.zone.HALL_OF_FLAMES)
        officer(p):expectDelegatedEvent('processEvent020_3')
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 50)
    end)

    it('lands the address in the Promenade instance with Thancred marked', function()
        local p = readyToFinish()
        p:assertQuestEnpc(questId, bahamut.enpcClass.THANCRED_DOCK, bahamut.questIcon.PLATE, 'Com0u5_Thancred_Final')
    end)

    it('plays the Promenade crowd lines without advancing', function()
        local p = readyToFinish()
        for _, speaker in ipairs(
            {
                { 'Com0u5_Sophiane', 'processEvent030_2' },
                { 'Com0u5_Blanhylt', 'processEvent030_3' },
                { 'Com0u5_Aleyn',    'processEvent030_4' },
                { 'Com0u5_Ufhiroh',  'processEvent030_5' },
                { 'Com0u5_Sedodo',   'processEvent030_6' },
            }) do
            talkAtPromenade(p, speaker[1]):expectDelegatedEvent(speaker[2])
            p:advanceEvent():expectSucceeded():assertPrivateArea(pastArea, promenadeType)
            assert(progOf(p) == 50)
        end
    end)

    it('completes the full production route and returns to the public Promenade', function()
        local p = readyToFinish()
        finish(p)
    end)

    for _, case in ipairs(
        {
            { name = 'without the sibling fifth quests', completed = {}, arg = 0 },
            {
                name = 'once both sibling fifth quests are complete',
                completed =
                {
                    bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN,
                    bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR,
                },
                arg = 1,
            },
            {
                name = 'with only one sibling fifth quest complete',
                completed = { bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN },
                arg = 0,
            },
        }) do
        it('passes arg4 ' .. case.arg .. ' to the final talk ' .. case.name, function()
            local p = start(
                {
                    zoneId = bahamut.zone.ULDAH_209,
                    privateArea = pastArea,
                    privateAreaType = promenadeType,
                    prog = 50,
                    completed = case.completed,
                })
            finalTalk(p)
            assert(delegatedNumber(p, 'processEvent030') == case.arg)
        end)
    end

    for _, prog in ipairs({ 20, 25 }) do
        it('asks back into the docks instance at Prog ' .. prog, function()
            local p = start({ prog = prog })
            moveToDocks(p)
            p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
            pushTo(p, bahamut.zone.WESTERN_THANALAN, entryName):expectDelegatedEvent(joinAsk)
                :expectNoDelegatedEvent('contentsJoinAskInBasaClass')
            p:advanceEvent(1):expectSucceeded()
                :assertZone(bahamut.zone.WESTERN_THANALAN):assertPrivateArea(pastArea, docksType)
            assert(progOf(p) == prog, 'the return must not advance')
        end)
    end

    for _, answer in ipairs({ 0, 2 }) do
        it('stays on the public docks when the return ask answers ' .. answer, function()
            local p = start({ prog = 20 })
            moveToDocks(p)
            pushTo(p, bahamut.zone.WESTERN_THANALAN, entryName):expectDelegatedEvent(joinAsk)
            p:advanceEvent(answer):expectSucceeded()
            p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPublicArea()
            assert(progOf(p) == 20)
        end)
    end

    it('asks back into the Promenade instance at Prog 50', function()
        local p = start({ prog = 50 })
        moveTo(p, bahamut.zone.ULDAH_209, promenadePost.x, promenadePost.y, promenadePost.z)
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, promenadeName)
        pushTo(p, bahamut.zone.ULDAH_209, promenadeName):expectDelegatedEvent(joinAsk)
            :expectNoDelegatedEvent('processEvent025')
        p:advanceEvent(1):expectSucceeded()
            :assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(pastArea, promenadeType)
        assert(progOf(p) == 50)
    end)

    it('grants only once and leaves no way back after completion', function()
        local p = readyToFinish()
        finish(p)
        p.player:completeZoneIn()
        pushTo(p, bahamut.zone.ULDAH_209, promenadeName):expectNoDelegatedEvent(joinAsk)
            :expectNoDelegatedEvent('processEvent030'):assertNoQuest(questId)
        p:assertPublicArea()
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('retries an interrupted final scene without another battle', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!release')
        p:assertHasQuest(questId)
        assert(progOf(p) == 50)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    it('refuses a replacement run while the final scene is open', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!quest remove ' .. questId)
        chat(p, '!quest add ' .. questId)
        p.player:seedCharVar(progName, 50)
        p:advanceEvent():expectSucceeded():assertHasQuest(questId)
        assert(progOf(p) == 50)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        assert(messageCount(p, nil, 0x04, 25086) == 0)
    end)

    it('does not credit an old battle to a replacement quest', function()
        local p = start()
        accept(p)

        enterBattle(p)
        defeatTargets(p, function()
            chat(p, '!quest remove ' .. questId)
            chat(p, '!quest add ' .. questId)
            p.player:seedCharVar(progName, 10)
        end)
        p:assertPublicArea():assertHasQuest(questId)
        assert(progOf(p) == 10)
        assert(p.player:getCharVar('Quest[' .. questId .. ']Milestone:battle:won') == 0)
    end)

    describe('content script', function()
        local starterId = 0x100
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001
        local contentName = 'SimpleContentCom0u501'
        local spawnIds = bahamut.battleNpcSpawn.WESTERN_THANALAN
        local questActorId = bahamut.actorId.QUEST_MASK + questId

        -- One module load per case; the mocks record every send, warp and transition.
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
            worldManager.warpToPrivateArea = function(_, _, name, level, x, y, z, rot)
                rec.ops[#rec.ops + 1] = { tag = 'private', name = name, level = level, x = x, y = y, z = z, rot = rot }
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
                        }, { __index = bahamut }),
                }, { __index = _G })

            local chunk, err = loadfile(contentPath)
            assert(chunk, 'failed to loadfile ' .. contentPath .. ': ' .. tostring(err))
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()

            local questRun = { isValid = function() return true end }
            questRun.transition = function(_, change)
                rec.ops[#rec.ops + 1] =
                { tag = 'transition', from = change.prog.from, to = change.prog.to, milestone = change.milestone }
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
            area.sendGameMessageLocalizedDisplayName = function(_, sender, id, messageType, displayId)
                rec.ops[#rec.ops + 1] =
                { tag = 'msgLoc', sender = sender, id = id, messageType = messageType, displayId = displayId }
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

        it('spawns one group of four, prints the retail lines and lands the win in the docks instance', function()
            local w = load()
            assert(#w.rec.spawns == 4 and w.rec.spawns[1] == spawnIds.MAELSTROM_MARAUDER_1 and
                w.rec.spawns[2] == spawnIds.MAELSTROM_MARAUDER_2 and w.rec.spawns[3] == spawnIds.MAELSTROM_BRUTE_1 and
                w.rec.spawns[4] == spawnIds.MAELSTROM_ARCHER_1, 'the ambush is two marauders, a brute and an archer')

            w.tick()
            local seen = expectLines(w.rec, 0,
                {
                    { tag = 'msg', id = bahamut.gameMessage.BOUND_BY_DUTY },
                    { tag = 'msg', id = bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, param = marauder, count = 4 },
                    {
                        tag = 'msgLoc',
                        sender = questActorId,
                        id = bahamut.questText.burningMan.AMBUSH_TAUNT,
                        messageType = bahamut.messageType.SAY,
                        displayId = marauder,
                    },
                }, 'entry')
            assert(#opsTagged(w.rec, 'engage') == 4, 'every soldier engages the owner on arrival')
            w.tick(2)
            seen = expectLines(w.rec, seen, {}, 'before the time line')
            w.tick()
            seen = expectLines(w.rec, seen,
                { { tag = 'msg', id = bahamut.gameMessage.TIME_REMAINING, param = 30 } }, 'time line')

            for index = 0, 2 do
                w.kill(mobBase + index)
            end

            w.tick()
            seen = expectLines(w.rec, seen, {}, 'one soldier left')

            w.kill(mobBase + 3)
            w.tick()
            expectLines(w.rec, seen,
                {
                    { tag = 'attention', id = bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, param = questId },
                    { tag = 'msg',       id = bahamut.gameMessage.UNBOUND_FROM_DUTY },
                }, 'win')
            local transitions = opsTagged(w.rec, 'transition')
            assert(#transitions == 1 and transitions[1].from == 10 and transitions[1].to == 20 and
                transitions[1].milestone == 'battle:won')
            local landings = opsTagged(w.rec, 'private')
            assert(#landings == 1 and landings[1].name == pastArea and landings[1].level == docksType and
                landings[1].x == fieldPost.x and landings[1].z == fieldPost.z, 'the win lands in the docks instance')
            assert(#opsTagged(w.rec, 'eject') == 0 and #opsTagged(w.rec, 'finished') == 1)
            w.tick(3)
            assert(#opsTagged(w.rec, 'finished') == 1 and unboundCount(w.rec) == 1, 'a finished run stays quiet')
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
            assert(#opsTagged(w.rec, 'finished') == 0, 'the reminders run out before the limit')
        end)

        it('ejects past the push circle on timeout and abort, and leaves a knockout in place', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#opsTagged(w.rec, 'finished') == 0)
            w.tick()
            local ejects = opsTagged(w.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == -2178.000 and ejects[1].z == -426.000 and ejects[1].rot == -1.571,
                'the timeout ejects past the entry circle')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'transition') == 0 and unboundCount(w.rec) == 1)
            assert(#opsTagged(w.rec, 'private') == 0, 'a failed run never reaches the docks instance')

            local aborted = load()
            aborted.tick()
            aborted.content.onAbort(aborted.starter, aborted.area)
            aborted.content.onAbort(aborted.starter, aborted.area)
            ejects = opsTagged(aborted.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == -2178.000 and unboundCount(aborted.rec) == 1,
                'an abort ejects once to the same point')

            local ko = load()
            ko.tick(2)
            ko.starter.dead = true
            ko.tick(3)
            assert(#opsTagged(ko.rec, 'eject') == 0 and #opsTagged(ko.rec, 'private') == 0 and
                #opsTagged(ko.rec, 'finished') == 1 and unboundCount(ko.rec) == 1, 'a knockout releases the duty in place')
        end)
    end)
end)


describe('Know Your Enemy walkthrough', function()
    local questId = bahamut.quest.grandCompany.immortalFlames.KNOW_YOUR_ENEMY
    local questPath = 'scripts/quests/grand_company/immortal_flames/06_Know_Your_Enemy.lua'
    local contentPath = 'scripts/instances/quests/Western_Thanalan/Know_Your_Enemy.lua'
    local directorPath = 'Quest/SimpleQuestBattle/QuestDirectorCom0u601'
    local progName = 'Quest[' .. questId .. ']Prog'
    local sceneName = 'Quest[' .. questId .. ']ScenePending'
    local startEvent = 'processEventAUBREYStart'
    local entryName = 'Com0u6_Battle_Entry'
    local contentName = 'SimpleContentCom0u601'
    local fieldPost = { x = -1597.000, y = 55.710, z = 251.000 }
    local pastArea = 'PrivateAreaMasterPast'
    local landingType = 13
    local journalByProg = { [10] = 0, [20] = 1, [30] = 2 }
    local ceruleumShock = bahamut.quest.grandCompany.maelstrom.CERULEUM_SHOCK
    local appetite = bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION
    local OBTAIN_ITEM = 25246
    -- Production member 114 in the first instance slot.
    local targetId = 1073741824 + bahamut.zone.WESTERN_THANALAN * 524288 + 0x40000 + 114
    local lifts =
    {
        { name = 'Wellhead_Lift_Lvl1', zone = bahamut.zone.ULDAH,     scene = 'processEvent_elevator_nq1F', menu = 'elevatorAskUldah001', notice = true },
        { name = 'Wellhead_Lift_Lvl2', zone = bahamut.zone.ULDAH_209, scene = 'processEvent_elevator_nq2F', menu = 'elevatorAskUldah002', notice = true },
        { name = 'Wellhead_Lift_Lvl3', zone = bahamut.zone.ULDAH_209, scene = 'processEvent_elevator_nq3F', menu = 'elevatorAskUldah003', notice = false },
    }

    local function chat(p, text)
        p.last = p.player:sendChat(text)
        p:expectSucceeded()
    end

    -- missing names one sibling fifth quest to leave out of the attended speeches.
    local function start(options)
        options = options or {}
        local completed =
        {
            bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES,
            bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME,
            bahamut.quest.grandCompany.immortalFlames.BURNING_A_HOLE_IN_ONES_POCKET,
            bahamut.quest.grandCompany.immortalFlames.ARMS_RACE,
        }
        if not options.withoutPrerequisite then
            completed[#completed + 1] = bahamut.quest.grandCompany.immortalFlames.BURNING_MAN
        end

        for _, id in ipairs({ bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN, bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR }) do
            if id ~= options.missing then completed[#completed + 1] = id end
        end

        for _, id in ipairs(options.completed or {}) do completed[#completed + 1] = id end

        local p = bahamut.test.walkthrough.start(
            {
                zoneId = options.zoneId or bahamut.zone.HALL_OF_FLAMES,
                privateArea = options.privateArea,
                privateAreaType = options.privateAreaType,
                mainSkill = options.mainSkill or 3,
                level = options.level or 25,
                completed = completed,
                quests = options.prog ~= nil and { { id = questId, phase = journalByProg[options.prog] } } or nil,
                gmLevel = 3,
            })
        chat(p, '!setgc 3 127')
        chat(p, '!setgc 0 0')
        if options.prog ~= nil then
            p.player:seedCharVar(progName, options.prog)
        end

        return p
    end

    local function startAtLanding(options)
        options = options or {}
        options.zoneId = bahamut.zone.ULDAH_209
        options.privateArea = pastArea
        options.privateAreaType = landingType
        return start(options)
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

    local function talkAtLanding(p, name)
        return talkTo(p, bahamut.zone.ULDAH_209, name, pastArea, landingType)
    end

    local function officer(p)
        return talkTo(p, bahamut.zone.HALL_OF_FLAMES, 'Flame_Aubrey')
    end

    -- A lift's menu is the pushCommand notice its command kicks (type 5).
    local function useLift(p, lift)
        return p:trigger(actorIn(p, lift.zone, lift.name), 'pushCommand', 5):expectSucceeded()
    end

    local function progOf(p)
        return p.player:getCharVar(progName)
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

    -- The 0x0130 payload frames the event name as tag 0x02, bytes, NUL; the next
    -- parameter is the delegated number (src/common/protocol/game/support/lua_params.h).
    local function delegatedNumber(p, name)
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
                        local tag = payload[at + #name + 2]
                        local value = at + #name + 3
                        if tag == 0x00 or tag == 0x01 then
                            return ((payload[value] * 0x100 + payload[value + 1]) * 0x100 + payload[value + 2]) * 0x100 +
                                payload[value + 3]
                        elseif tag == 0x0C then
                            return payload[value]
                        elseif tag == 0x1B then
                            return payload[value] * 0x100 + payload[value + 1]
                        end

                        error(name .. ' must carry a numeric argument, got tag ' .. tostring(tag))
                    end
                end
            end
        end

        error(name .. ' was not delegated')
    end

    local function accept(p)
        officer(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
        assert(progOf(p) == 10)
    end

    local function clearWarpNotice(p)
        local director = p:findDirector('AfterQuestWarpDirector')
        assert(director ~= 0, 'the warp must stage its retail notice director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd():expectNoDelegatedEvent('processEvent_005_03')
    end

    local function rideLift(p, lift)
        useLift(p, lift):expectEventFn('elevatorQuestAskEvent'):expectNoEventFn(lift.menu)
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent(lift.scene)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(pastArea, landingType)
        p.player:completeZoneIn()
        if lift.notice then clearWarpNotice(p) end
    end

    local function enterBattle(p)
        moveTo(p, bahamut.zone.WESTERN_THANALAN, fieldPost.x, fieldPost.y, fieldPost.z)
        p:trigger(actorIn(p, bahamut.zone.WESTERN_THANALAN, entryName), 'pushDefault', 'push'):expectSucceeded()
            :expectDelegatedEvent('contentsJoinAskInBasaClass')
        p:advanceEvent(1):expectSucceeded():assertPrivateArea(contentName, 1)
        local director = p:findDirector(directorPath)
        assert(director ~= 0, 'entry must create the retail director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectEnd()
        p.player:completeZoneIn()
    end

    local function defeatCharledore(p, beforeKill)
        p:tickContentUpdate():drain()
        assert(p.app:mobPosition(targetId) ~= nil, 'the duty must spawn Charledore')
        if beforeKill then beforeKill() end

        p:damageMob(targetId, 999999)
        assert(p.app:mobAIState(targetId) == 'Dead')
        p:tickContentUpdate():drain()
    end

    -- The won duel holds the owner in the instance until the notice has played the scene.
    local function playVictoryNotice(p, arg)
        local director = p:findDirector('AfterQuestWarpDirector')
        assert(director ~= 0, 'the win must stage its retail notice director')
        p:trigger(director, 'noticeEvent', 5):expectSucceeded():expectDelegatedEvent('questBaseRewardSeting')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent_005_03')
        assert(delegatedNumber(p, 'processEvent_005_03') == arg, 'the scene must carry arg ' .. arg)
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(p.player:getCharVar(sceneName) == 0, 'the played scene clears its pending mark')
    end

    -- com0u510 fades in only after a warp. A warp streams a zone-in; the notice director's spawn sends none.
    local function expectWarped(p)
        local sends = p.last and p.last.zoneInClientSends
        assert(sends ~= nil and #sends > 0, 'the scene must be followed by a warp')
        return p
    end

    local function finalTalk(p)
        return talkAtLanding(p, 'Com0u6_Cid_Landing'):expectDelegatedEvent('processEvent_010')
    end

    local function finish(p)
        finalTalk(p)
        p:advanceEvent():expectSucceeded():expectEnd():assertNoQuest(questId)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 1, 'settlement must grant EXP once')
        assert(messageCount(p, nil, 0x04, 25086) == 1, 'settlement must complete once')
        assert(messageCount(p, nil, 0x04, OBTAIN_ITEM) == 1, 'settlement must award the Flame Seals once')
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea()
    end

    -- Settlement saves against stored progress, which seeded CharVars never reach.
    local function readyToFinish()
        local p = start()
        accept(p)
        -- Lvl3 stages no notice, so each later notice is the duel's own.
        moveTo(p, bahamut.zone.ULDAH_209)
        rideLift(p, lifts[3])
        talkAtLanding(p, 'Com0u6_Ebolaff'):expectDelegatedEvent('processEvent_005')
        p:advanceEvent():expectSucceeded():expectEnd():assertPublicArea()
        p.player:completeZoneIn()
        enterBattle(p)
        defeatCharledore(p)
        playVictoryNotice(p, 1)
        p.player:completeZoneIn()
        clearWarpNotice(p)
        moveTo(p, bahamut.zone.ULDAH_209)
        rideLift(p, lifts[3])
        return p
    end

    it('declares native EXP, 300 Flame Seals and the Com0u601 duel', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(quest.settlement == 'native')
        assert(reward.exp == 1891)
        assert(reward.seal_company == bahamut.grandCompany.IMMORTAL_FLAMES and reward.seal_amount == 300)
        assert(reward.consume == nil and reward.items == nil, 'Know Your Enemy hands over no key item')
        assert(quest.contentAreas.field.content == contentName and quest.contentAreas.field.maxPartySize == 3)
        assert(bahamut.instance.lookup.SimpleContentCom0u601 == 'Western_Thanalan/Know_Your_Enemy')
        for _, case in ipairs(
            {
                { 0, bahamut.enpcClass.EBOLAFF,           bahamut.questIcon.MAP,   'Com0u6_Ebolaff' },
                { 1, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE,  entryName },
                { 2, bahamut.enpcClass.CID,               bahamut.questIcon.PLATE, 'Com0u6_Cid_Landing' },
            }) do
            local found = false
            for _, row in ipairs(quest.phases[case[1]].enpcs) do
                if type(row) == 'table' and row.uniqueId == case[4] then
                    assert(row.enpc == case[2] and row.icon == case[3], 'phase ' .. case[1] .. ' arms ' .. case[4])
                    found = true
                end
            end

            assert(found, 'phase ' .. case[1] .. ' must arm ' .. case[4])
        end

        local marker = bahamut.journalMarker.knowYourEnemy
        for name, value in pairs(
            {
                EBOLAFF = 11170501,
                WELLHEAD_LIFT_LVL1 = 11170502,
                WELLHEAD_LIFT_LVL2 = 11170503,
                BATTLE_ENTRY = 11170504,
                CID = 11170505,
                WELLHEAD_LIFT_LVL3 = 11170506,
            }) do
            assert(marker[name] == value, name .. ' must be marker ' .. value)
        end

        for phase, expected in pairs(
            {
                [0] = { 11170501, 11170502, 11170503, 11170506 },
                [1] = { 11170504 },
                [2] = { 11170505, 11170502, 11170503, 11170506 },
            }) do
            local markers = quest.phases[phase].markers
            assert(#markers == #expected, 'phase ' .. phase .. ' must list ' .. #expected .. ' markers')
            for index, value in ipairs(expected) do
                assert(markers[index] == value, 'phase ' .. phase .. ' marker ' .. index .. ' must be ' .. value)
            end
        end

        assert(quest.phases[3].markers == nil, 'the completed phase marks nothing')
    end)

    it('refuses the offer and the hint without Burning Man', function()
        local p = start({ withoutPrerequisite = true })
        officer(p):expectNoDelegatedEvent(startEvent):expectNoDelegatedEvent('processEvent_hint'):assertNoQuest(questId)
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

    for _, company in ipairs({ 1, 2 }) do
        it('refuses the offer and the hint to grand company ' .. company, function()
            local p = start()
            chat(p, '!setgc ' .. company .. ' 11')
            officer(p):expectNoDelegatedEvent(startEvent):expectNoDelegatedEvent('processEvent_hint'):assertNoQuest(questId)
        end)
    end

    it('accepts the orders from an enlisted Immortal Flames member', function()
        local p = start()
        chat(p, '!setgc 3 11')
        accept(p)
    end)

    -- It Kills with Fire offers on the same officer to an enlisted level-30 member.
    it('offers the orders over It Kills with Fire to an enlisted member', function()
        local p = start({ level = 30 })
        chat(p, '!setgc 3 11')
        officer(p):expectDelegatedEvent(startEvent):expectNoDelegatedEvent('processEventAubreyStart')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId)
            :assertNoQuest(bahamut.quest.grandCompany.immortalFlames.IT_KILLS_WITH_FIRE_ULDAH)
        assert(progOf(p) == 10)
    end)

    it('lets It Kills with Fire outrank the hint for an enlisted member', function()
        local p = start({ level = 30, missing = bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR })
        chat(p, '!setgc 3 11')
        officer(p):expectDelegatedEvent('processEventAubreyStart'):expectNoDelegatedEvent('processEvent_hint')
            :expectNoDelegatedEvent(startEvent)
    end)

    for _, missing in ipairs(
        {
            bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN,
            bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR,
        }) do
        it('answers with the hint and no orders without ' .. missing, function()
            local p = start({ missing = missing })
            officer(p):expectDelegatedEvent('processEvent_hint'):expectNoDelegatedEvent(startEvent)
            p:advanceEvent(1):expectSucceeded():expectEnd():assertNoQuest(questId)
            officer(p):expectDelegatedEvent('processEvent_hint'):expectNoDelegatedEvent(startEvent)
        end)
    end

    it('accepts Aubrey\'s orders at Prog 10 and marks E\'bolaff', function()
        local p = start()
        -- The overlay only reaches a session whose zone-in completed, as a live one has.
        p.player:completeZoneIn()
        officer(p):expectDelegatedEvent(startEvent):expectNoDelegatedEvent('processEvent_hint')
        p:advanceEvent(1):expectSucceeded():expectEnd():assertHasQuest(questId):assertPhase(questId, 0)
        assert(progOf(p) == 10)
        p:assertQuestEnpc(questId, bahamut.enpcClass.EBOLAFF, bahamut.questIcon.MAP, 'Com0u6_Ebolaff')
        -- questEnpcFlag reports -1 for a row the current phase does not derive.
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, entryName)
    end)

    it('keeps the orders open after a decline', function()
        local p = start()
        officer(p):expectDelegatedEvent(startEvent)
        p:advanceEvent(2):expectSucceeded():expectEnd():assertNoQuest(questId)
        officer(p):expectDelegatedEvent(startEvent)
    end)

    it('repeats Aubrey\'s orders at Prog 10', function()
        local p = start()
        accept(p)
        officer(p):expectDelegatedEvent('processEvent_000'):expectNoDelegatedEvent(startEvent)
        p:advanceEvent():expectSucceeded()
        assert(progOf(p) == 10)
    end)

    for _, lift in ipairs(lifts) do
        for _, prog in ipairs({ 10, 30 }) do
            it('rides ' .. lift.name .. ' into the landing instance at Prog ' .. prog, function()
                local p = start({ zoneId = lift.zone, prog = prog })
                rideLift(p, lift)
                assert(progOf(p) == prog, 'the lift must not advance')
                assert(lift.notice or p:findDirector('AfterQuestWarpDirector') == 0, 'the empty nq3F stages no notice')
            end)
        end

        it('falls back to the ' .. lift.name .. ' floor menu when the ask is declined', function()
            local p = start({ zoneId = lift.zone, prog = 10 })
            useLift(p, lift):expectEventFn('elevatorQuestAskEvent')
            p:advanceEvent(2):expectSucceeded():expectEventFn(lift.menu):expectNoDelegatedEvent(lift.scene)
            p:advanceEvent(0):expectSucceeded():expectEnd()
            p:assertZone(lift.zone):assertPublicArea()
            assert(progOf(p) == 10)
        end)
    end

    it('keeps the normal lift menu outside the lift steps', function()
        local p = start({ zoneId = bahamut.zone.ULDAH, prog = 20 })
        useLift(p, lifts[1]):expectEventFn('elevatorAskUldah001'):expectNoEventFn('elevatorQuestAskEvent')
        p:advanceEvent(0):expectSucceeded():expectEnd()
        assert(progOf(p) == 20)
    end)

    it('advances at E\'bolaff and returns to the public landing', function()
        local p = startAtLanding({ prog = 10 })
        talkAtLanding(p, 'Com0u6_Ebolaff'):expectDelegatedEvent('processEvent_005')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(bahamut.zone.ULDAH_209):assertPublicArea():assertPhase(questId, 1)
        assert(progOf(p) == 20)
        p.player:completeZoneIn()
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, bahamut.questIcon.HIDE, entryName)
        p:assertQuestEnpc(questId, bahamut.enpcClass.EBOLAFF, -1, 'Com0u6_Ebolaff')
    end)

    it('gives Cid no talk before the duel', function()
        local p = startAtLanding({ prog = 10 })
        talkAtLanding(p, 'Com0u6_Cid_Landing'):expectNoDelegatedEvent('processEvent_010')
            :expectNoDelegatedEvent('processEvent_005_03')
        assert(progOf(p) == 10)
    end)

    for _, case in ipairs(
        {
            {
                prog = 10,
                lines =
                {
                    { 'Com0u6_Jijina',    'processEvent_005_01' },
                    { 'Com0u6_Saelbmoht', 'processEvent_005_02' },
                    { 'Com0u6_Stangyth',  'processEvent_005_05' },
                    { 'Com0u6_Goodife',   'processEvent_005_06' },
                    { 'Com0u6_Violenne',  'processEvent_005_07' },
                },
            },
            {
                prog = 30,
                lines =
                {
                    { 'Com0u6_Jijina',    'processEvent_010_01' },
                    { 'Com0u6_Saelbmoht', 'processEvent_010_02' },
                    { 'Com0u6_Ebolaff',   'processEvent_010_03' },
                    { 'Com0u6_Stangyth',  'processEvent_010_05' },
                    { 'Com0u6_Goodife',   'processEvent_010_06' },
                    { 'Com0u6_Violenne',  'processEvent_010_07' },
                },
            },
        }) do
        it('plays the landing crowd lines without advancing at Prog ' .. case.prog, function()
            local p = startAtLanding({ prog = case.prog })
            for _, line in ipairs(case.lines) do
                talkAtLanding(p, line[1]):expectDelegatedEvent(line[2])
                p:advanceEvent():expectSucceeded():assertPrivateArea(pastArea, landingType)
                assert(progOf(p) == case.prog, line[1] .. ' must hold Prog ' .. case.prog)
            end
        end)
    end

    it('asks into the Com0u601 duel at Prog 20', function()
        local p = start({ prog = 20 })
        enterBattle(p)
        assert(progOf(p) == 20)
    end)

    it('wins the duel, plays the scene inside the instance and returns to the post', function()
        local p = start({ prog = 20 })
        enterBattle(p)
        defeatCharledore(p)
        assert(messageCount(p, nil, 0x04, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE) == 1, 'the win toasts once')
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPrivateArea(contentName, 1):assertPhase(questId, 2)
        assert(progOf(p) == 30)
        assert(p.player:getCharVar(sceneName) == 1, 'the scene waits on the notice')
        playVictoryNotice(p, 1)
        p:assertZone(bahamut.zone.WESTERN_THANALAN):assertPublicArea()
        p.player:completeZoneIn()
        clearWarpNotice(p)
        p:assertQuestEnpc(questId, bahamut.enpcClass.CID, bahamut.questIcon.PLATE, 'Com0u6_Cid_Landing')
        p:assertQuestEnpc(questId, bahamut.enpcClass.OBJECTIVE_TRIGGER, -1, entryName)
    end)

    for _, case in ipairs(
        {
            { name = 'without a sibling sixth quest',   completed = {},                          arg = 1 },
            { name = 'after Ceruleum Shock',            completed = { ceruleumShock },           arg = 0 },
            { name = 'after Appetite for Destruction',  completed = { appetite },                arg = 0 },
            { name = 'after both sibling sixth quests', completed = { ceruleumShock, appetite }, arg = 0 },
        }) do
        it('replays a dropped scene on a later notice with arg ' .. case.arg .. ' ' .. case.name, function()
            local p = start({ prog = 30, completed = case.completed })
            p.player:seedCharVar(sceneName, 1)
            p:seedDirector('AfterQuestWarpDirector')
            playVictoryNotice(p, case.arg)
            expectWarped(p):assertZone(bahamut.zone.HALL_OF_FLAMES):assertPublicArea()
            assert(progOf(p) == 30)
        end)
    end

    it('ignores a warp notice with no scene pending', function()
        local p = start({ prog = 30 })
        p:seedDirector('AfterQuestWarpDirector')
        clearWarpNotice(p)
        assert(progOf(p) == 30)
    end)

    it('replays a dropped scene at Cid and talks on the next visit', function()
        local p = startAtLanding({ prog = 30 })
        p.player:seedCharVar(sceneName, 1)
        talkAtLanding(p, 'Com0u6_Cid_Landing'):expectDelegatedEvent('processEvent_005_03')
            :expectNoDelegatedEvent('processEvent_010')
        expectWarped(p:advanceEvent():expectSucceeded():expectEnd())
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(pastArea, landingType)
        assert(p.player:getCharVar(sceneName) == 0 and progOf(p) == 30)
        p.player:completeZoneIn()
        clearWarpNotice(p)
        finalTalk(p):expectNoDelegatedEvent('processEvent_005_03')
    end)

    it('replays a dropped scene inside the landing instance after a Prog 30 lift ride', function()
        local p = start({ zoneId = bahamut.zone.ULDAH, prog = 30 })
        p.player:seedCharVar(sceneName, 1)
        local lift = lifts[1]
        useLift(p, lift):expectEventFn('elevatorQuestAskEvent')
        p:advanceEvent(1):expectSucceeded():expectDelegatedEvent(lift.scene)
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(pastArea, landingType)
        p.player:completeZoneIn()
        -- The lift's arrival notice plays the pending scene, which warps again inside the instance.
        playVictoryNotice(p, 1)
        expectWarped(p):assertZone(bahamut.zone.ULDAH_209):assertPrivateArea(pastArea, landingType)
        assert(progOf(p) == 30)
        p.player:completeZoneIn()
        clearWarpNotice(p)
        finalTalk(p):expectNoDelegatedEvent('processEvent_005_03')
    end)

    for _, case in ipairs(
        {
            { completed = {},                          arg = 0 },
            { completed = { appetite },                arg = 1 },
            { completed = { ceruleumShock },           arg = 2 },
            { completed = { ceruleumShock, appetite }, arg = 3 },
        }) do
        it('passes arg ' .. case.arg .. ' to Cid\'s talk', function()
            local p = startAtLanding({ prog = 30, completed = case.completed })
            finalTalk(p)
            assert(delegatedNumber(p, 'processEvent_010') == case.arg)
        end)
    end

    it('completes the full production route and opens By Fire Reborn', function()
        local p = readyToFinish()
        finish(p)
        p.player:completeZoneIn()
        moveTo(p, bahamut.zone.HALL_OF_FLAMES)
        officer(p):expectDelegatedEvent('processEventAubreyStart'):expectNoDelegatedEvent(startEvent)
            :assertNoQuest(questId)
    end)

    it('retries an interrupted final talk without another duel', function()
        local p = readyToFinish()
        finalTalk(p)
        chat(p, '!release')
        p:assertHasQuest(questId)
        assert(progOf(p) == 30)
        assert(messageCount(p, 0x0139, 0x2E, 33935) == 0)
        finish(p)
    end)

    it('does not credit an old duel to a replacement quest', function()
        local p = start({ prog = 20 })
        enterBattle(p)
        defeatCharledore(p, function()
            chat(p, '!quest remove ' .. questId)
            chat(p, '!quest add ' .. questId)
            p.player:seedCharVar(progName, 20)
        end)
        p:assertPublicArea():assertHasQuest(questId)
        assert(progOf(p) == 20)
        assert(p.player:getCharVar(sceneName) == 0)
        assert(p.player:getCharVar('Quest[' .. questId .. ']Milestone:battle:won') == 0)
    end)

    describe('content script', function()
        local starterId = 0x100
        local mobBase = 0x4F000001
        local masterId = 0x5FF80001
        local failEject = { x = -1608.000, z = 251.000, rot = 1.571 }

        -- One module load per case; the mocks record every send, warp, write and transition.
        local function load(transitionResult)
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
            worldManager.warpToPrivateArea = function(_, _, name, level)
                rec.ops[#rec.ops + 1] = { tag = 'private', name = name, level = level }
            end

            local env = setmetatable(
                {
                    getWorldManager = function() return worldManager end,
                    getWorldMaster = function() return { actorId = masterId } end,
                    attentionMessage = function(_, id, param)
                        rec.ops[#rec.ops + 1] = { tag = 'attention', id = id, param = param }
                    end,
                    Quest =
                    {
                        getByQuestId = function(id)
                            assert(id == questId)
                            return
                            {
                                kickNoticeDirector = function(_, player)
                                    rec.ops[#rec.ops + 1] = { tag = 'kick', player = player.actorId }
                                end,
                            }
                        end,
                    },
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

            local questRun = { isValid = function() return true end }
            questRun.transition = function(_, change)
                rec.ops[#rec.ops + 1] =
                { tag = 'transition', from = change.prog.from, to = change.prog.to, milestone = change.milestone }
                return transitionResult or 'applied'
            end
            questRun.updateENpcs = function() end

            local starter =
            {
                actorId = starterId,
                dead = false,
                prog = 20,
                pos = { [0] = fieldPost.x, [1] = fieldPost.y, [2] = fieldPost.z },
            }
            starter.isDead = function(self) return self.dead end
            starter.getPrivateArea = function(self) return self.privateArea end
            starter.getQuest = function() return questRun end
            starter.getCharVar = function(self) return self.prog end
            starter.setCharVar = function(_, name, value)
                rec.ops[#rec.ops + 1] = { tag = 'var', name = name, value = value }
            end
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

        local function indexOf(rec, tag)
            for index, op in ipairs(rec.ops) do
                if op.tag == tag then
                    return index
                end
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

        it('spawns Charledore alone, prints the retail lines and holds the win for the scene', function()
            local w = load()
            assert(#w.rec.spawns == 1 and w.rec.spawns[1] == bahamut.battleNpcSpawn.WESTERN_THANALAN.CHARLEDORE_THE_STEADFAST,
                'the duel is Charledore alone')

            w.tick()
            local lines = opsTagged(w.rec, 'msg')
            assert(#lines == 2, 'the opener prints two lines')
            assert(lines[1].id == bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP and
                lines[1].param == bahamut.displayName.CHARLEDORE_THE_STEADFAST and lines[1].count == 1,
                'the objective names Charledore in the singular form')
            assert(lines[2].id == bahamut.gameMessage.BOUND_BY_DUTY, 'the bind follows the objective')
            assert(#opsTagged(w.rec, 'engage') == 1, 'Charledore engages the owner on arrival')
            w.tick(2)
            assert(#opsTagged(w.rec, 'msg') == 2, 'the time line follows a few seconds later')
            w.tick()
            lines = opsTagged(w.rec, 'msg')
            assert(#lines == 3 and lines[3].id == bahamut.gameMessage.TIME_REMAINING and lines[3].param == 30)

            w.kill(mobBase)
            w.tick()
            local attentions = opsTagged(w.rec, 'attention')
            assert(#attentions == 1 and attentions[1].id == bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE and
                attentions[1].param == questId, 'the win toasts once')
            local transitions = opsTagged(w.rec, 'transition')
            assert(#transitions == 1 and transitions[1].from == 20 and transitions[1].to == 30 and
                transitions[1].milestone == 'battle:won')
            local vars = opsTagged(w.rec, 'var')
            assert(#vars == 1 and vars[1].name == sceneName and vars[1].value == 1, 'the win marks the scene pending')
            assert(unboundCount(w.rec) == 1 and #opsTagged(w.rec, 'finished') == 1)
            local kicks = opsTagged(w.rec, 'kick')
            assert(#kicks == 1 and kicks[1].player == starterId, 'the win kicks the quest notice once')
            assert(indexOf(w.rec, 'var') < indexOf(w.rec, 'kick') and indexOf(w.rec, 'finished') < indexOf(w.rec, 'kick'),
                'the notice is kicked after the scene mark and the finish')
            assert(#opsTagged(w.rec, 'eject') == 0 and #opsTagged(w.rec, 'private') == 0,
                'the owner stays in the instance for the scene')
            w.tick(3)
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'kick') == 1, 'a finished run stays quiet')
        end)

        it('ejects past the push circle without a scene when the win is refused', function()
            local w = load('refused')
            w.tick()
            w.kill(mobBase)
            w.tick()
            local ejects = opsTagged(w.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == failEject.x and ejects[1].z == failEject.z and ejects[1].rot == failEject.rot)
            assert(#opsTagged(w.rec, 'kick') == 0 and #opsTagged(w.rec, 'var') == 0, 'a refused win plays no scene')
        end)

        for _, axis in ipairs({ { name = 'x', index = 0, centre = fieldPost.x }, { name = 'z', index = 2, centre = fieldPost.z } }) do
            it('ejects past the push circle once the owner leaves the 45-yalm boundary on ' .. axis.name, function()
                local w = load()
                w.tick()
                w.starter.pos[axis.index] = axis.centre + 44
                w.tick()
                assert(#opsTagged(w.rec, 'finished') == 0 and #opsTagged(w.rec, 'eject') == 0, '44 yalms stays inside')
                w.starter.pos[axis.index] = axis.centre + 46
                w.tick()
                local ejects = opsTagged(w.rec, 'eject')
                assert(#ejects == 1 and ejects[1].x == failEject.x and ejects[1].z == failEject.z and ejects[1].rot == failEject.rot,
                    '46 yalms ejects past the entry circle')
                assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'transition') == 0 and unboundCount(w.rec) == 1)
            end)
        end

        it('ejects past the push circle on timeout and abort, and leaves a knockout in place', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(#opsTagged(w.rec, 'finished') == 0)
            w.tick()
            local ejects = opsTagged(w.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == failEject.x and ejects[1].z == failEject.z and ejects[1].rot == failEject.rot,
                'the timeout ejects past the entry circle')
            assert(#opsTagged(w.rec, 'finished') == 1 and #opsTagged(w.rec, 'transition') == 0 and unboundCount(w.rec) == 1)

            local aborted = load()
            aborted.tick()
            aborted.content.onAbort(aborted.starter, aborted.area)
            aborted.content.onAbort(aborted.starter, aborted.area)
            ejects = opsTagged(aborted.rec, 'eject')
            assert(#ejects == 1 and ejects[1].x == failEject.x and unboundCount(aborted.rec) == 1,
                'an abort ejects once to the same point')

            local ko = load()
            ko.tick(2)
            ko.starter.dead = true
            ko.tick(3)
            assert(#opsTagged(ko.rec, 'eject') == 0 and #opsTagged(ko.rec, 'kick') == 0 and
                #opsTagged(ko.rec, 'finished') == 1 and unboundCount(ko.rec) == 1, 'a knockout releases the duty in place')
        end)
    end)
end)
