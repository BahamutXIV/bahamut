-----------------------------------
-- Quest: Hearing Confession
-- Quest ID: 110763
-- Quest Actor: Wld0g2
-- Wiki: https://bahamut.miraheze.org/wiki/Hearing_Confession
-- Seq 0: Hear the confessions of Flavielle, Keketo, Ceadda, and Thimm
-- Seq 1: Return to Swaenhylt
-----------------------------------

local quest = Quest:new(bahamut.quest.side.HEARING_CONFESSION)

quest.flags =
{
    TalkedFlavielle = 0,
    TalkedKeketo = 1,
    TalkedCeadda = 2,
    TalkedThimm = 3,
}

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 300,
        items = { { itemId = bahamut.item.STRAW_HAT }, { itemId = bahamut.item.FLATBREAD, quantity = 12 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

local souls =
{
    { name = 'Flavielle', flag = 'TalkedFlavielle' },
    { name = 'Keketo',    flag = 'TalkedKeketo' },
    { name = 'Ceadda',    flag = 'TalkedCeadda' },
    { name = 'Thimm',     flag = 'TalkedThimm' },
}

quest.phases =
{
    [0] =
    {
        markers =
        {
            {
                marker = bahamut.journalMarker.hearingConfession.FLAVIELLE,
                when = function(player) return not quest:getFlag(player, 'TalkedFlavielle') end,
            },
            {
                marker = bahamut.journalMarker.hearingConfession.KEKETO,
                when = function(player) return not quest:getFlag(player, 'TalkedKeketo') end,
            },
            {
                marker = bahamut.journalMarker.hearingConfession.CEADDA,
                when = function(player) return not quest:getFlag(player, 'TalkedCeadda') end,
            },
            {
                marker = bahamut.journalMarker.hearingConfession.THIMM,
                when = function(player) return not quest:getFlag(player, 'TalkedThimm') end,
            },
        },
    },

    [1] = { markers = { bahamut.journalMarker.hearingConfession.SWAENHYLT } },
}

quest.onAbandonQuest = function(player)
    local swaenhylt = getWorldManager():getActorInWorldByUniqueId('Swaenhylt')
    if swaenhylt ~= nil and quest.canAcceptQuest(player) then
        swaenhylt:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    for _, soul in ipairs(souls) do
        local penitent = getWorldManager():getActorInWorldByUniqueId(soul.name)
        if penitent ~= nil then
            penitent:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end
end

local function hasAllSoulsConfessed(player)
    for _, soul in ipairs(souls) do
        if not quest:getFlag(player, soul.flag) then
            return false
        end
    end

    return true
end

local function acceptFromSwaenhylt(player, npc)
    return quest:sequence(
        quest:event('processEventSwaenhyltStart'):actor(getStaticActor('Wld0g2')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.side.HEARING_CONFESSION) == false then
                return true
            end

            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            for _, soul in ipairs(souls) do
                local penitent = getWorldManager():getActorInWorldByUniqueId(soul.name)
                if penitent ~= nil then
                    penitent:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.AVAILABLE)
                end
            end

            return true
        end))
end

local completeTheConfessions = quest:transition(
    {
        milestone = 'objectives:complete',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

-- Record the confession before checking whether the set is complete.
local function recordSoul(flag)
    return function(player, npc)
        quest:setFlag(player, flag, true)
        if hasAllSoulsConfessed(player) then
            if completeTheConfessions(player) == 'applied' then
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

local turnInToSwaenhylt = quest:turnIn(advanceToCompletion)

local function soulPending(zoneId, npcName, flag, speakEvent, priority)
    return
    {
        priority = priority,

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
                [speakEvent] = recordSoul(flag),
            },
        },
    }
end

local function soulAnswered(zoneId, npcName, flag, afterEvent, priority)
    return
    {
        priority = priority,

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
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Swaenhylt'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromSwaenhylt,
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

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Swaenhylt'] = quest:progressEvent('processEvent000_2'),
        },
    },

    soulPending(bahamut.zone.GRIDANIA, 'Flavielle', 'TalkedFlavielle', 'processEvent005'),
    soulAnswered(bahamut.zone.GRIDANIA, 'Flavielle', 'TalkedFlavielle', 'processEvent005_2'),

    soulPending(bahamut.zone.SOUTH_SHROUD, 'Keketo', 'TalkedKeketo', 'processEvent010'),
    soulAnswered(bahamut.zone.SOUTH_SHROUD, 'Keketo', 'TalkedKeketo', 'processEvent010_2'),

    soulPending(bahamut.zone.LIMSA_LOMINSA_230, 'Ceadda', 'TalkedCeadda', 'processEvent015'),
    soulAnswered(bahamut.zone.LIMSA_LOMINSA_230, 'Ceadda', 'TalkedCeadda', 'processEvent015_2'),

    -- Keep Thimm below his A Call to Arms routes.
    soulPending(bahamut.zone.ULDAH, 'Thimm', 'TalkedThimm', 'processEvent020', bahamut.questPriority.DEFAULT),
    soulAnswered(bahamut.zone.ULDAH, 'Thimm', 'TalkedThimm', 'processEvent020_2', bahamut.questPriority.FALLBACK),

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Swaenhylt'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent025'),
            },

            onFinish =
            {
                ['processEvent025'] = turnInToSwaenhylt,
            },
        },
    },
}

return quest
