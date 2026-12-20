-----------------------------------
-- Spec: Miner class quests
-----------------------------------

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/npc_linkshell.lua')
dofile('scripts/enum/action.lua')
dofile('scripts/enum/parley.lua')
dofile('scripts/utils/utils.lua')
dofile('scripts/globals/parley.lua')

local MINER = 39

local function newWalk(zoneId, level, completed, quests)
    local p = bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = MINER,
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

local function moveTo(p, zoneId)
    assert(p.player:gotoZone(zoneId), 'the walk should reach zone ' .. zoneId)
    p:assertZone(zoneId)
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

local function milestoneOf(questId, milestone)
    return 'Quest[' .. questId .. ']Milestone:' .. milestone
end

local function stepTalk(p, zoneId, uniqueId, questId, eventName, toPhase)
    talkTo(p, zoneId, uniqueId):expectDelegatedEvent(eventName)
    p:advanceEvent():expectSucceeded():expectEnd()
    p:assertPhase(questId, toPhase)
    assert(progOf(p, questId) == toPhase, 'the step holds Prog ' .. toPhase .. ', got ' .. tostring(progOf(p, questId)))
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

describe('A Piece of History walkthrough', function()
    local questId = bahamut.quest.class.miner.A_PIECE_OF_HISTORY
    local questPath = 'scripts/quests/class/min/01_A_Piece_of_History.lua'
    local prerequisite = bahamut.quest.mainScenario.FADE_TO_WHITE
    local finds = { bahamut.item.SHEEPS_EYE, bahamut.item.PETRIFIED_WOOD, bahamut.item.EWER_FRAGMENT }

    local function accept(p)
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectDelegatedEvent('processEventLinetteStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
    end

    local function reachMining(p)
        accept(p)
        moveTo(p, bahamut.zone.CENTRAL_THANALAN)
        stepTalk(p, bahamut.zone.CENTRAL_THANALAN, 'Z_Ssapa', questId, 'processEvent010', 5)
        talkTo(p, bahamut.zone.CENTRAL_THANALAN, 'Z_Ssapa'):expectDelegatedEvent('processEvent015_1')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('processEvent015_2')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 7)
        assert(progOf(p, questId) == 7)
    end

    it('declares the rewards, phases, and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        assert(quest.rewards['completion:event'].exp == 1760)
        assert(quest.rewards['completion:event'].gil == 20000)
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.ZSSAPA)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.aPieceOfHistory.ZSSAPA)
        assert(quest.phases[7].markers[1].marker == bahamut.journalMarker.aPieceOfHistory.OBJECTIVE)
        assert(quest.phases[7].markers[4].marker == bahamut.journalMarker.aPieceOfHistory.ZSSAPA2)
        assert(quest.phases[25].markers[1] == bahamut.journalMarker.aPieceOfHistory.LINETTE)
        assert(quest.offers[1][bahamut.zone.ULDAH_209].Linette.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
    end)

    it('does not offer without Fade to White', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20)
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectNoDelegatedEvent('processEventLinetteStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 20', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 19, { prerequisite })
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectNoDelegatedEvent('processEventLinetteStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { prerequisite })
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectDelegatedEvent('processEventLinetteStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('walks the route from the offer to completion', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { prerequisite })
        reachMining(p)
        p:assertQuestEnpc(questId, bahamut.enpcClass.ZSSAPA, bahamut.questIcon.MAP)

        -- The appraisal scene plays but holds the phase until all three finds are in hand.
        talkTo(p, bahamut.zone.CENTRAL_THANALAN, 'Z_Ssapa'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 7)

        for _, itemId in ipairs(finds) do
            chat(p, '!additem ' .. itemId .. ' 1 1')
        end

        talkTo(p, bahamut.zone.CENTRAL_THANALAN, 'Z_Ssapa'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 25)
        assert(progOf(p, questId) == 25)
        p:assertQuestEnpc(questId, bahamut.enpcClass.LINETTE, bahamut.questIcon.PLATE)

        moveTo(p, bahamut.zone.ULDAH_209)
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
        assert(p.player:getCharVar(milestoneOf(questId, 'completion:event')) == 0,
            'completion clears the quest variables')
    end)

    it('counts only the finds gained after the briefing', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { prerequisite })
        chat(p, '!additem ' .. bahamut.item.SHEEPS_EYE .. ' 1 1')
        reachMining(p)
        chat(p, '!additem ' .. bahamut.item.PETRIFIED_WOOD .. ' 1 1')
        chat(p, '!additem ' .. bahamut.item.EWER_FRAGMENT .. ' 1 1')
        talkTo(p, bahamut.zone.CENTRAL_THANALAN, 'Z_Ssapa'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 7)

        chat(p, '!additem ' .. bahamut.item.SHEEPS_EYE .. ' 1 1')
        talkTo(p, bahamut.zone.CENTRAL_THANALAN, 'Z_Ssapa'):expectDelegatedEvent('processEvent020')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 25)
        -- The delivery takes one of each find and leaves the stock held before the briefing.
        chat(p, '!delitem ' .. bahamut.item.SHEEPS_EYE)
        chat(p, '!delitem ' .. bahamut.item.PETRIFIED_WOOD)
    end)

    -- Abandoning and re-adding during the reward scene must not settle the replacement.
    it('does not complete a run replaced during the reward scene', function()
        local p = startAt(bahamut.zone.ULDAH_209, 20, questId, 25)
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        replaceDuringScene(p, questId)
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
    end)

    it('holds the reward while another class is active and pays once as a Miner again', function()
        local p = startAt(bahamut.zone.ULDAH_209, 20, questId, 25)

        chat(p, '!setjob gladiator')
        talkOffClass(p, bahamut.zone.ULDAH_209, 'Linette', 'processEvent050')
        p:assertHasQuest(questId):assertPhase(questId, 25)
        assert(progOf(p, questId) == 25, 'an off-class talk keeps Prog 25, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob miner')
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectDelegatedEvent('processEvent050')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)
end)

describe('Little Saboteurs walkthrough', function()
    local questId = bahamut.quest.class.miner.LITTLE_SABOTEURS
    local questPath = 'scripts/quests/class/min/02_Little_Saboteurs.lua'
    local prerequisite = bahamut.quest.class.miner.A_PIECE_OF_HISTORY

    it('declares the rewards, the linkpearl grant, and the Parley board', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 3420 and reward.gil == 30000)
        local granted = quest.rewards['roost:briefed'].npcLinkshells
        assert(#granted == 1 and granted[1] == bahamut.npcLinkshell.AMAJINA_SONS_MINERAL_CONCERN)
        assert(quest.phases[14].enpcs[1].push == true)
        assert(quest.phases[14].enpcs[1].icon == bahamut.questIcon.HIDE)
        assert(quest.phases[40].markers[2] == bahamut.journalMarker.littleSaboteurs.SESERUKKA)
        local handler = bahamut.parley.handlerFor('Min300_Coach_Driver')
        assert(handler ~= nil and handler.negotiationRow == 1201 and #handler.topics == 9)
        assert(bahamut.parley.topicIcon[handler.topics[1]] ~= nil)
    end)

    it('does not offer without A Piece of History', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 30)
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectNoDelegatedEvent('processEventLinetteStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 30', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 29, { prerequisite })
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectNoDelegatedEvent('processEventLinetteStart')
        p:assertNoQuest(questId)
    end)
end)

describe('Runaway Little Girl walkthrough', function()
    local questId = bahamut.quest.class.miner.RUNAWAY_LITTLE_GIRL
    local questPath = 'scripts/quests/class/min/03_Runaway_Little_Girl.lua'
    local prerequisite = bahamut.quest.class.miner.LITTLE_SABOTEURS

    it('declares the rewards, the linkpearl grant, and the pit gates', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 4720 and reward.gil == 36000)
        assert(#reward.commands == 1 and reward.commands[1] == bahamut.action.MASTER_OF_ROCK)
        local granted = quest.rewards['momodi:inquiry'].npcLinkshells
        assert(#granted == 1 and granted[1] == bahamut.npcLinkshell.AMAJINA_SONS_MINERAL_CONCERN)
        assert(quest.phases[5].enpcs[1].push == true)
        assert(quest.phases[13].enpcs[1].push == true)
        assert(quest.phases[13].markers[1] == bahamut.journalMarker.runawayLittleGirl.OBJECTIVE3)
        assert(quest.phases[20].markers[1] == bahamut.journalMarker.runawayLittleGirl.LINETTE)
    end)

    it('does not offer without Little Saboteurs', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 36)
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectNoDelegatedEvent('processEventLinetteStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 36', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 35, { prerequisite })
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectNoDelegatedEvent('processEventLinetteStart')
        p:assertNoQuest(questId)
    end)

    it('does not complete a run replaced during the reward scene', function()
        local p = startAt(bahamut.zone.ULDAH_209, 36, questId, 20)
        talkTo(p, bahamut.zone.ULDAH_209, 'Linette'):expectDelegatedEvent('processEvent040')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        replaceDuringScene(p, questId)
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
    end)
end)
