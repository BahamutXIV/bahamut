-----------------------------------
-- Quest: Food for Thought
-- Quest ID: 110641
-- Quest Actor: Etc1l8
-- Wiki: https://bahamut.miraheze.org/wiki/Food_for_Thought
-- Seq 0: Talk up Dympna's cooking to five regulars
-- Seq 1: Report back to Dympna
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.FOOD_FOR_THOUGHT)

quest.flags =
{
    PsychedAergwynt = 0,
    PsychedFerdillaix = 1,
    PsychedBuburoon = 2,
    PsychedRbaharra = 3,
    PsychedFufuna = 4,
}

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1120,
        gil = 10000,
        items = { { itemId = bahamut.item.PADDED_SHEEPSKIN_DUCKBILLS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

local psychedCounter = 0
local informantsWanted = 5
local psychEmote = 'emoteDefault1'

-- The regulars Dympna sends the adventurer to, in journal order; the offer
-- marks them all and an abandon clears them again.
local informants = { 'Aergwynt', 'Ferdillaix', 'Buburoon', 'Rbaharra', 'Fufuna' }

quest.onAbandonQuest = function(player)
    local dympna = getWorldManager():getActorInWorldByUniqueId('Dympna')
    if dympna ~= nil and quest.canAcceptQuest(player) then
        dympna:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    for _, name in ipairs(informants) do
        local informant = getWorldManager():getActorInWorldByUniqueId(name)
        if informant ~= nil then
            informant:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end
end

local function recordPsych(player, npc, activeQuest, flag, resultEvent)
    if quest:getFlag(player, flag) then
        return
    end

    callClientFunction(player, 'delegateEvent',
        player, getStaticActor('Etc1l8'), resultEvent, nil, nil, nil)
    quest:setFlag(activeQuest, flag, true)

    local nextCount = activeQuest:getCounter(psychedCounter) + 1
    if nextCount >= informantsWanted then
        local result = quest:transition(player,
            {
                milestone = 'objectives:complete',
                prog = { from = 0, to = 1 },
                journal =
                {
                    phase = 1,
                    counters = { [psychedCounter] = informantsWanted },
                },
                -- The delegateEvent call above yields, so this resumes on the coroutine.
                cause = 'coroutineComplete',
            })
        if result == 'applied' then
            attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
            attentionMessage(player, bahamut.gameMessage.RUMOR_SPREAD, 0, nextCount, informantsWanted)
            npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end

        return
    end

    activeQuest:incrementCounter(psychedCounter, 1)
    activeQuest:saveData()
    npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    -- Message 51059 reports the completed rumor count out of five.
    attentionMessage(player, bahamut.gameMessage.RUMOR_SPREAD, 0, nextCount, informantsWanted)
end

local function rumorPending(zoneId, npcName, flag, speakEvent, resultEvent)
    return
    {
        check = function(player, prog)
            return prog == 0 and not quest:getFlag(player, flag)
        end,

        [zoneId] =
        {
            [npcName] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent(speakEvent),
                onEmote = function(player, npc, activeQuest, emote)
                    if emote == psychEmote then
                        recordPsych(player, npc, activeQuest, flag, resultEvent)
                    end
                end,
            },
        },
    }
end

local function rumorSpread(zoneId, npcName, flag, afterEvent)
    return
    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, flag)
        end,

        [zoneId] =
        {
            [npcName] = quest:progressEvent(afterEvent),
        },
    }
end

local function acceptFromDympna(player, npc)
    return quest:sequence(
        quest:event('processEventOffersStart'):actor(getStaticActor('Etc1l8')):expect(1),
        quest:lambda(function(player)
            if player:addQuest(bahamut.quest.side.FOOD_FOR_THOUGHT) == false then
                return true
            end

            npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
            for _, name in ipairs(informants) do
                local informant = getWorldManager():getActorInWorldByUniqueId(name)
                if informant ~= nil then
                    informant:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
                end
            end

            return true
        end))
end

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToDympna = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Dympna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromDympna,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Dympna'] = quest:progressEvent('processEventOffersAfter'),
        },
    },

    rumorPending(bahamut.zone.LIMSA_LOMINSA, 'Aergwynt', 'PsychedAergwynt',
        'processEventAergwyntSpeak', 'processEventAergwynt'),
    rumorSpread(bahamut.zone.LIMSA_LOMINSA, 'Aergwynt', 'PsychedAergwynt', 'processEventAergwyntAfter'),

    rumorPending(bahamut.zone.LIMSA_LOMINSA_230, 'Ferdillaix', 'PsychedFerdillaix',
        'processEventFerdillaixSpeak', 'processEventFerdillaix'),
    rumorSpread(bahamut.zone.LIMSA_LOMINSA_230, 'Ferdillaix', 'PsychedFerdillaix', 'processEventFerdillaixAfter'),

    rumorPending(bahamut.zone.LIMSA_LOMINSA_230, 'Buburoon', 'PsychedBuburoon',
        'processEventBuburoonSpeak', 'processEventBuburoon'),
    rumorSpread(bahamut.zone.LIMSA_LOMINSA_230, 'Buburoon', 'PsychedBuburoon', 'processEventBuburoonAfter'),

    rumorPending(bahamut.zone.LIMSA_LOMINSA_230, 'Rbaharra', 'PsychedRbaharra',
        'processEventBaharraSpeak', 'processEventBaharra'),
    rumorSpread(bahamut.zone.LIMSA_LOMINSA_230, 'Rbaharra', 'PsychedRbaharra', 'processEventBaharraAfter'),

    rumorPending(bahamut.zone.LIMSA_LOMINSA_230, 'Fufuna', 'PsychedFufuna',
        'processEventFufunaSpeak', 'processEventFufuna'),
    rumorSpread(bahamut.zone.LIMSA_LOMINSA_230, 'Fufuna', 'PsychedFufuna', 'processEventFufunaAfter'),

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Dympna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventClear'),
            },

            onFinish =
            {
                ['processEventClear'] = turnInToDympna,
            },
        },
    },
}

return quest
