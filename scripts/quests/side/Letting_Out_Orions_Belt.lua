-----------------------------------
-- Quest: Letting Out Orion's Belt
-- Quest ID: 110772
-- Quest Actor: Wld0l2
-- Wiki: https://bahamut.miraheze.org/wiki/Letting_Out_Orion's_Belt
-- Seq 0: Hear out the four gourmands
-- Seq 1: Return to Ahldskyf
-----------------------------------

local quest = Quest:new(bahamut.quest.side.LETTING_OUT_ORIONS_BELT)

quest.flags =
{
    TalkedFzhumii = 0,
    TalkedShoshoma = 1,
    TalkedDacaJinjahl = 2,
    TalkedAentfoet = 3,
}

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 300,
        gil = 5000,
        items = { { itemId = bahamut.item.HEMPEN_KECKS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

local gourmands =
{
    { name = 'Fzhumii',      flag = 'TalkedFzhumii' },
    { name = 'Shoshoma',     flag = 'TalkedShoshoma' },
    { name = 'Daca_Jinjahl', flag = 'TalkedDacaJinjahl' },
    { name = 'Aentfoet',     flag = 'TalkedAentfoet' },
}

quest.phases =
{
    [0] =
    {
        markers =
        {
            {
                marker = bahamut.journalMarker.lettingOutOrionsBelt.FZHUMII,
                when = function(player) return not quest:getFlag(player, 'TalkedFzhumii') end,
            },
            {
                marker = bahamut.journalMarker.lettingOutOrionsBelt.SHOSHOMA,
                when = function(player) return not quest:getFlag(player, 'TalkedShoshoma') end,
            },
            {
                marker = bahamut.journalMarker.lettingOutOrionsBelt.DACA_JINJAHL,
                when = function(player) return not quest:getFlag(player, 'TalkedDacaJinjahl') end,
            },
            {
                marker = bahamut.journalMarker.lettingOutOrionsBelt.AENTFOET,
                when = function(player) return not quest:getFlag(player, 'TalkedAentfoet') end,
            },
        },
    },

    [1] = { markers = { bahamut.journalMarker.lettingOutOrionsBelt.AHLDSKYF } },
}

quest.onAbandonQuest = function(player)
    local ahldskyf = getWorldManager():getActorInWorldByUniqueId('Ahldskyf')
    if ahldskyf ~= nil and quest.canAcceptQuest(player) then
        ahldskyf:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    for _, gourmand in ipairs(gourmands) do
        local informant = getWorldManager():getActorInWorldByUniqueId(gourmand.name)
        if informant ~= nil then
            informant:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end
end

local function hasAllGourmandsTalked(player)
    for _, gourmand in ipairs(gourmands) do
        if not quest:getFlag(player, gourmand.flag) then
            return false
        end
    end

    return true
end

local function acceptFromAhldskyf(player, npc)
    return quest:sequence(
        quest:event('processEventAhldskyffStart'):actor(getStaticActor('Wld0l2')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.side.LETTING_OUT_ORIONS_BELT) == false then
                return true
            end

            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            for _, gourmand in ipairs(gourmands) do
                local informant = getWorldManager():getActorInWorldByUniqueId(gourmand.name)
                if informant ~= nil then
                    informant:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.AVAILABLE)
                end
            end

            return true
        end))
end

local completeTheRounds = quest:transition(
    {
        milestone = 'objectives:complete',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

-- Record the answer before checking whether the set is complete.
local function recordGourmand(flag)
    return function(player, npc)
        quest:setFlag(player, flag, true)
        if hasAllGourmandsTalked(player) then
            if completeTheRounds(player) == 'applied' then
                attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
            end
        end

        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToAhldskyf = quest:turnIn(advanceToCompletion)

local function gourmandPending(zoneId, npcName, flag, speakEvent)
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
            },

            onFinish =
            {
                [speakEvent] = recordGourmand(flag),
            },
        },
    }
end

local function gourmandAnswered(zoneId, npcName, flag, afterEvent)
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

quest.offers =
{
    {
        -- Sniffing Out a Profit follows this quest on Ahldskyf.
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Ahldskyf'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromAhldskyf,
            },
        },
    },
}

quest.sections =
{
    -- Keep these beats below Sniffing Out a Profit.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Ahldskyf'] = quest:progressEvent('processEventAhldskyffStart_1'),
        },
    },

    gourmandPending(bahamut.zone.LIMSA_LOMINSA, 'Fzhumii', 'TalkedFzhumii', 'processEvent000'),
    gourmandAnswered(bahamut.zone.LIMSA_LOMINSA, 'Fzhumii', 'TalkedFzhumii', 'processEvent000_1'),

    gourmandPending(bahamut.zone.LIMSA_LOMINSA_230, 'Shoshoma', 'TalkedShoshoma', 'processEvent005'),
    gourmandAnswered(bahamut.zone.LIMSA_LOMINSA_230, 'Shoshoma', 'TalkedShoshoma', 'processEvent005_1'),

    gourmandPending(bahamut.zone.LIMSA_LOMINSA_230, 'Daca_Jinjahl', 'TalkedDacaJinjahl', 'processEvent010'),
    gourmandAnswered(bahamut.zone.LIMSA_LOMINSA_230, 'Daca_Jinjahl', 'TalkedDacaJinjahl', 'processEvent010_1'),

    gourmandPending(bahamut.zone.LIMSA_LOMINSA_230, 'Aentfoet', 'TalkedAentfoet', 'processEvent015'),
    gourmandAnswered(bahamut.zone.LIMSA_LOMINSA_230, 'Aentfoet', 'TalkedAentfoet', 'processEvent015_1'),

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Ahldskyf'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent020'),
            },

            onFinish =
            {
                ['processEvent020'] = turnInToAhldskyf,
            },
        },
    },
}

return quest
