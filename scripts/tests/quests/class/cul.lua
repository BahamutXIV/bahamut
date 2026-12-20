-----------------------------------
-- Spec: Culinarian class quests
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
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/enum/action.lua')
dofile('scripts/enum/parley.lua')
dofile('scripts/utils/utils.lua')
dofile('scripts/globals/parley.lua')
dofile('scripts/globals/interaction/quest_items.lua')

local CULINARIAN = 36

local function newWalk(zoneId, level, completed, quests)
    local p = bahamut.test.walkthrough.start(
        {
            zoneId = zoneId,
            mainSkill = CULINARIAN,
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

-- A talk with no quest scene falls to the default talk, which may or may not need a final advance.
local function dismiss(p)
    local sends = p.last.clientSends
    for index = 1, #sends do
        if sends[index].opcode == 0x131 then
            return
        end
    end

    p:advanceEvent():expectSucceeded():expectEnd()
end

describe('Showdown walkthrough', function()
    local questId = bahamut.quest.class.culinarian.SHOWDOWN
    local questPath = 'scripts/quests/class/cul/01_Showdown.lua'
    local zone = bahamut.zone.LIMSA_LOMINSA_230

    it('declares the rewards, phases, and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 1760 and reward.gil == 15000)
        assert(quest.phases[5].enpcs[1].enpc == bahamut.enpcClass.PRUDENTIA)
        assert(quest.phases[5].enpcs[2].enpc == bahamut.enpcClass.PULMIA)
        assert(quest.phases[5].markers[1].marker == bahamut.journalMarker.showdown.PRUDENTIA)
        assert(quest.offers[1][zone].Charlys.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
    end)

    it('does not offer below level 20', function()
        local p = newWalk(zone, 19)
        talkTo(p, zone, 'Charlys'):expectNoDelegatedEvent('processEventCharlysStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(zone, 20)
        talkTo(p, zone, 'Charlys'):expectDelegatedEvent('processEventCharlysStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)
end)

describe('Something in the Soup walkthrough', function()
    local questId = bahamut.quest.class.culinarian.SOMETHING_IN_THE_SOUP
    local questPath = 'scripts/quests/class/cul/03_Something_in_the_Soup.lua'
    local prerequisite = bahamut.quest.class.culinarian.MYSTERY_OF_THE_GASTRONOME_GONE_HOME
    local zone = bahamut.zone.LIMSA_LOMINSA_230

    it('declares the rewards, phases, and markers', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 4720 and reward.gil == 36000)
        assert(quest.phases[5].enpcs[1].enpc == bahamut.enpcClass.PRUDENTIA)
        assert(quest.phases[10].enpcs[1].enpc == bahamut.enpcClass.GERULF)
        assert(quest.phases[25].markers[1] == bahamut.journalMarker.somethingInTheSoup.OBJECTIVE4)
        assert(quest.offers[1][zone].Prudentia.onSpawnGraphic == bahamut.questGraphic.AVAILABLE)
    end)

    it('does not offer without Mystery of the Gastronome Gone Home', function()
        local p = newWalk(zone, 36)
        talkTo(p, zone, 'Prudentia'):expectNoDelegatedEvent('processEventPrudentiaStart')
        p:assertNoQuest(questId)
    end)

    it('does not offer below level 36', function()
        local p = newWalk(zone, 35, { prerequisite })
        talkTo(p, zone, 'Prudentia'):expectNoDelegatedEvent('processEventPrudentiaStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(zone, 36, { prerequisite })
        talkTo(p, zone, 'Prudentia'):expectDelegatedEvent('processEventPrudentiaStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)

    it('keeps a specialist material for a later talk while the bag is full', function()
        local p = startAt(zone, 36, questId, 10)
        p:fillBag(bahamut.item.POTION)
        talkTo(p, zone, 'Gerulf'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(p.player:getCharVar('Quest[' .. questId .. ']MeatGiven') == 0,
            'a full bag must leave the meat unrecorded')

        chat(p, '!delitem ' .. bahamut.item.POTION)
        talkTo(p, zone, 'Gerulf'):expectDelegatedEvent('processEvent030')
        p:advanceEvent():expectSucceeded():expectEnd()
        assert(p.player:getCharVar('Quest[' .. questId .. ']MeatGiven') == 1,
            'a later talk with room must hand the meat over and record it')
    end)

    it('keeps the Bethel step while the bag lacks room for both Devilshrooms', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local onFinish
        for _, section in ipairs(quest.sections) do
            local zoneRoutes = section[zone]
            if zoneRoutes ~= nil and zoneRoutes.onFinish ~= nil then
                onFinish = onFinish or zoneRoutes.onFinish.processEvent050
            end
        end

        assert(onFinish, 'the Bethel scene must own a finish handler')
        local transitions = {}
        local owned =
        {
            questId = questId,
            getPhase = function() return 0 end,
            getCounter = function() return 0 end,
            transition = function(_self, spec)
                transitions[#transitions + 1] = spec
                return 'applied'
            end,
            updateENpcs = function() end,
        }
        local bag =
        {
            capacity = 2,
            stacks = { { itemId = bahamut.item.POTION, quantity = 1, quality = 1 } },
            added = {},
            getItemAtSlot = function(self, slot) return self.stacks[slot + 1] end,
            getItemCount = function() return 0 end,
            addItem = function(self, itemId, quantity)
                self.added[#self.added + 1] = { itemId = itemId, quantity = quantity }
                return bahamut.invError.SUCCESS
            end,
        }
        local player =
        {
            getID = function() return 0x5c4 end,
            getQuest = function() return owned end,
            getCharVar = function() return 0 end,
            getItemPackage = function() return bag end,
            sendGameMessage = function() end,
        }
        local savedWorldMaster, savedItemData = _G.getWorldMaster, _G.getItemData
        _G.getWorldMaster = function() return {} end
        _G.getItemData = function() return { maxStack = 1, isRare = false } end
        local ok, err = pcall(function()
            bahamut.quest.clearCompletions(player:getID())
            bahamut.quest.armCompletion(player, owned, 'eventFinish')
            onFinish(player, {}, owned, 'processEvent050', 'eventFinish', 1)
            assert(#transitions == 0 and #bag.added == 0,
                'one free slot must keep the step and both Devilshrooms')

            bag.stacks = {}
            bahamut.quest.armCompletion(player, owned, 'eventFinish')
            onFinish(player, {}, owned, 'processEvent050', 'eventFinish', 1)
            assert(#transitions == 1 and transitions[1].milestone == 'bethel:witnessed' and
                #bag.added == 1 and bag.added[1].itemId == bahamut.item.DEVILSHROOM and
                bag.added[1].quantity == 2,
                'a later finish with room must take the step and grant both')
        end)
        _G.getWorldMaster, _G.getItemData = savedWorldMaster, savedItemData
        bahamut.quest.clearCompletions(player:getID())
        assert(ok, err)
    end)

    it('does not complete a run replaced during the reward scene', function()
        local p = startAt(zone, 36, questId, 30, { 'Chased' })
        talkTo(p, zone, 'Charlys'):expectDelegatedEvent('processEvent070')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        replaceDuringScene(p, questId)
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
    end)
end)

describe('Mystery of the Gastronome Gone Home walkthrough', function()
    local questId = bahamut.quest.class.culinarian.MYSTERY_OF_THE_GASTRONOME_GONE_HOME
    local questPath = 'scripts/quests/class/cul/02_Mystery_of_the_Gastronome_Gone_Home.lua'
    local prerequisite = bahamut.quest.class.culinarian.SHOWDOWN
    local limsa = bahamut.zone.LIMSA_LOMINSA_230

    it('declares the rewards, phases, and Parley board', function()
        local quest = bahamut.test.msq.loadFixtureScript(questPath)
        local reward = quest.rewards['completion:event']
        assert(reward.exp == 3420 and reward.gil == 30000)
        assert(quest.phases[10].enpcs[3].enpc == bahamut.enpcClass.THICKSET_TAILOR)
        assert(quest.phases[30].enpcs[1].push == true)
        assert(quest.phases[35].markers[1] == bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.CHARLYS3)
        local handler = bahamut.parley.handlerFor('Cul300_Thickset_Tailor')
        assert(handler ~= nil and handler.negotiationRow == 3001 and #handler.topics == 9)
        assert(bahamut.parley.topicIcon[handler.topics[1]] ~= nil)
    end)

    it('does not offer without Showdown', function()
        local p = newWalk(limsa, 30)
        -- Charlys offers Showdown with the same scene key, so only the quest tells them apart.
        talkTo(p, limsa, 'Charlys'):expectDelegatedEvent('processEventCharlysStart')
        p:advanceEvent(1):expectSucceeded()
        p:assertNoQuest(questId):assertHasQuest(bahamut.quest.class.culinarian.SHOWDOWN)
    end)

    it('does not offer below level 30', function()
        local p = newWalk(limsa, 29, { prerequisite })
        talkTo(p, limsa, 'Charlys'):expectNoDelegatedEvent('processEventCharlysStart')
        p:assertNoQuest(questId)
    end)

    it('leaves no quest when the offer is declined', function()
        local p = newWalk(limsa, 30, { prerequisite })
        talkTo(p, limsa, 'Charlys'):expectDelegatedEvent('processEventCharlysStart')
        p:advanceEvent(0):expectSucceeded():expectEnd():assertNoQuest(questId)
    end)
    it('does not complete a run replaced during the reward scene', function()
        local p = startAt(limsa, 30, questId, 35)
        talkTo(p, limsa, 'Charlys'):expectDelegatedEvent('processEvent035')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        replaceDuringScene(p, questId)
        p:assertHasQuest(questId)
        assert(progOf(p, questId) == 0, 'the replacement keeps Prog 0, got ' .. tostring(progOf(p, questId)))
    end)

    it('holds the reward while another class is active and pays once as a Culinarian again', function()
        local p = startAt(limsa, 30, questId, 35)

        chat(p, '!setjob gladiator')
        talkTo(p, limsa, 'Charlys'):expectNoDelegatedEvent('processEvent035')
        dismiss(p)
        p:assertHasQuest(questId):assertPhase(questId, 35)
        assert(progOf(p, questId) == 35, 'an off-class talk keeps Prog 35, got ' .. tostring(progOf(p, questId)))

        chat(p, '!setjob culinarian')
        talkTo(p, limsa, 'Charlys'):expectDelegatedEvent('processEvent035')
        p:advanceEvent():expectSucceeded():expectDelegatedEvent('sqrwa')
        p:advanceEvent():expectSucceeded():expectEnd()
        p:assertNoQuest(questId)
    end)
end)
