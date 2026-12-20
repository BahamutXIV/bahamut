-----------------------------------
-- Spec: Alchemist class quests
-----------------------------------

-- A --file filter that names only this spec skips the framework files.
if not (bahamut and bahamut.test and bahamut.test.walkthrough) then
    dofile('scripts/tests/helpers/walkthrough.lua')
end

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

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

local ALCHEMIST = 35

local function newWalk(zoneId, level, completed, quests)
    local p = bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = ALCHEMIST,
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

local function payloadText(packet)
    local chars = {}
    for index = 1, #packet.payload do
        local byte = packet.payload[index]
        chars[#chars + 1] = byte >= 32 and byte < 127 and string.char(byte) or '.'
    end

    return table.concat(chars)
end

-- The harness has no inventory read, so the delete command's own report says whether one was held.
-- The command only sees quality 1, so a probe says nothing about a high quality copy.
local function holdsItem(p, itemId)
    chat(p, '!delitem ' .. itemId)
    local sends = p.last.clientSends
    for index = 1, #sends do
        if payloadText(sends[index]):find('Requested removal of 1', 1, true) then
            chat(p, '!additem ' .. itemId .. ' 1 1')
            return true
        end
    end

    return false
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

describe('Sleep, Cousin of Death walkthrough', function()
    local questId = bahamut.quest.class.alchemist.SLEEP_COUSIN_OF_DEATH
    local questPath = 'scripts/quests/class/alc/01_Sleep_Cousin_of_Death.lua'
    local prerequisite = bahamut.quest.mainScenario.FADE_TO_WHITE
    local mole = bahamut.item.MUMMIFIED_MOLE
    local medication = bahamut.item.POTENT_MEDICATION

    local function accept(p)
        talkTo(p, bahamut.zone.ULDAH_209, 'Nogeloix'):expectDelegatedEvent('processEventNogeloixStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertHasQuest(questId):assertPhase(questId, 0)
    end

    local function reachSynthesis(p)
        accept(p)
        moveTo(p, bahamut.zone.CENTRAL_THANALAN)
        stepTalk(p, bahamut.zone.CENTRAL_THANALAN, 'Nomomo', questId, 'processEvent010', 5)
        moveTo(p, bahamut.zone.ULDAH_209)
    end

    it('declares the rewards, phases, and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 1760 and reward.gil == 20000)
        assert(quest.phases[0].enpcs[1].enpc == bahamut.enpcClass.NOMOMO)
        assert(quest.phases[0].markers[1] == bahamut.journalMarker.sleepCousinOfDeath.NOMOMO)
        assert(quest.phases[5].markers[1] == bahamut.journalMarker.sleepCousinOfDeath.NOGELOIX)
        assert(quest.phases[7].enpcs[1].enpc == bahamut.enpcClass.SLYHHIA)
        assert(quest.phases[10].markers[1] == bahamut.journalMarker.sleepCousinOfDeath.OBJECTIVE)
        assert(quest.phases[15].markers[1] == bahamut.journalMarker.sleepCousinOfDeath.NOGELOIX2)
        assert(quest.offers[1][bahamut.zone.ULDAH_209].Nogeloix.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
    end)

    it('does not offer without Fade to White', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20)
        talkTo(p, bahamut.zone.ULDAH_209, 'Nogeloix'):expectNoDelegatedEvent('processEventNogeloixStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 20', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 19, { prerequisite })
        talkTo(p, bahamut.zone.ULDAH_209, 'Nogeloix'):expectNoDelegatedEvent('processEventNogeloixStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { prerequisite })
        talkTo(p, bahamut.zone.ULDAH_209, 'Nogeloix'):expectDelegatedEvent('processEventNogeloixStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('counts only a medication made after the Mole grant', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { prerequisite })
        chat(p, '!additem ' .. medication .. ' 1 1')
        reachSynthesis(p)
        talkTo(p, bahamut.zone.ULDAH_209, 'Nogeloix'):expectNoDelegatedEvent('processEvent015')
        p:assertPhase(questId, 5)

        chat(p, '!additem ' .. medication .. ' 1 1')
        stepTalk(p, bahamut.zone.ULDAH_209, 'Nogeloix', questId, 'processEvent015', 7)
    end)

    it('hands a lost Mole out again only after a total loss', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { prerequisite })
        reachSynthesis(p)
        moveTo(p, bahamut.zone.CENTRAL_THANALAN)
        -- Holding the Mole, a second visit adds nothing.
        talkTo(p, bahamut.zone.CENTRAL_THANALAN, 'Nomomo'):expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded():expectEnd()
        chat(p, '!delitem ' .. mole)
        assert(not holdsItem(p, mole), 'a second visit keeps the single Mole')

        talkTo(p, bahamut.zone.CENTRAL_THANALAN, 'Nomomo'):expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(holdsItem(p, mole), 'a total loss is made good')
        p:assertPhase(questId, 5)
    end)

    it('keeps the Mole for a later talk while the bag is full', function()
        local p = newWalk(bahamut.zone.ULDAH_209, 20, { prerequisite })
        accept(p)
        moveTo(p, bahamut.zone.CENTRAL_THANALAN)
        p:fillBag(bahamut.item.POTION)
        talkTo(p, bahamut.zone.CENTRAL_THANALAN, 'Nomomo'):expectDelegatedEvent('processEvent010')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertPhase(questId, 0)
        assert(progOf(p, questId) == 0, 'a full bag keeps Prog 0, got ' .. tostring(progOf(p, questId)))
        assert(not holdsItem(p, mole), 'a full bag must not lose a Mole to a saved step')

        chat(p, '!delitem ' .. bahamut.item.POTION)
        stepTalk(p, bahamut.zone.CENTRAL_THANALAN, 'Nomomo', questId, 'processEvent010', 5)
        assert(holdsItem(p, mole), 'a later talk with room hands the Mole over')
    end)

    -- Abandoning and re-adding during the reward scene must not settle the replacement.
    it('does not complete a run replaced during the reward scene', function()
        local p = startAt(bahamut.zone.ULDAH_209, 20, questId, 15)
        talkTo(p, bahamut.zone.ULDAH_209, 'Nogeloix'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        replaceDuringScene(p, questId)
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
    end)

    it('holds the report while another class is active and pays once as an Alchemist again', function()
        local p = startAt(bahamut.zone.ULDAH_209, 20, questId, 15)

        chat(p, '!setjob gladiator')
        talkOffClass(p, bahamut.zone.ULDAH_209, 'Nogeloix', 'processEvent030')
        p:assertHasQuest(questId):assertPhase(questId, 15)
        assert(progOf(p, questId) == 15, 'an off-class talk keeps Prog 15, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob alchemist')
        talkTo(p, bahamut.zone.ULDAH_209, 'Nogeloix'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)
end)
