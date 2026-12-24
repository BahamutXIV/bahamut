-----------------------------------
-- Quest: Seeing the Seers
-- Quest ID: 110674
-- Quest Actor: Etc3g0
-- Wiki: https://bahamut.miraheze.org/wiki/Seeing_the_Seers
-- Seq 0: make the rounds of the five seers
-- Seq 243: report the rounds back to Kinnison
-- Seq 244: complete
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.SEEING_THE_SEERS)

quest.flags =
{
    TalkedMestonnaux = 0,
    TalkedSybell = 1,
    TalkedNellaure = 2,
    TalkedKhumaMoshroca = 4,
    TalkedLefwyne = 8,
}

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 200,
        items = { { itemId = bahamut.item.SHEEPSKIN_MITTS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 243
end

-- The seers Kinnison sends the player to, in the order he names them; the
-- rounds are done once every one of them has been heard.
local seerNames =
{
    'Mestonnaux',
    'Sybell',
    'Khuma_Moshroca',
    'Lefwyne',
    'Nellaure',
}

local seerFlags =
{
    'TalkedMestonnaux',
    'TalkedSybell',
    'TalkedKhumaMoshroca',
    'TalkedLefwyne',
    'TalkedNellaure',
}

quest.onAbandonQuest = function(player)
    local kinnison = getWorldManager():getActorInWorldByUniqueId('Kinnison')
    if kinnison ~= nil and quest.canAcceptQuest(player) then
        kinnison:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    for _, name in ipairs(seerNames) do
        local seer = getWorldManager():getActorInWorldByUniqueId(name)
        if seer ~= nil then
            seer:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end
end

local completeTheRounds = quest:transition(
    {
        milestone = 'objectives:complete',
        prog = { to = 243 },
        journal = { phase = 243 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 244 },
        journal = { phase = 244 },
    })

local function hasAllSeersHeard(player)
    for _, flag in ipairs(seerFlags) do
        if not quest:getFlag(player, flag) then
            return false
        end
    end

    return true
end

local function acceptFromKinnison(player, npc)
    local questActor = getStaticActor('Etc3g0')
    return quest:sequence(
        quest:event('processEventOffersStart'):actor(questActor):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.side.SEEING_THE_SEERS) == false then
                return true
            end

            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            for _, name in ipairs(seerNames) do
                local seer = getWorldManager():getActorInWorldByUniqueId(name)
                if seer ~= nil then
                    seer:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.AVAILABLE)
                end
            end

            return true
        end))
end

-- The section that routed here matched on the seer still being unheard, so the
-- action records the answer and only then asks whether the last one is in.
local function recordSeer(flag)
    return function(player, npc)
        quest:setFlag(player, flag, true)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        if hasAllSeersHeard(player) then
            completeTheRounds(player)
        end
    end
end

local turnInToKinnison = quest:turnIn(advanceToCompletion)

-- Every seer answers the same two actions, so the sections literal states them
-- per seer rather than repeating the shape ten times. A seer who also answers
-- another quest's section takes an explicit tier.
local function seerPending(npcName, flag, speakEvent, priority)
    return
    {
        priority = priority,

        check = function(player, prog)
            return prog == 0 and not quest:getFlag(player, flag)
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            [npcName] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent(speakEvent),
            },

            onFinish =
            {
                [speakEvent] = recordSeer(flag),
            },
        },
    }
end

local function seerHeard(npcName, flag, afterEvent, priority)
    return
    {
        priority = priority,

        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, flag)
        end,

        [bahamut.zone.GRIDANIA_206] =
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
            ['Kinnison'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromKinnison,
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
            ['Kinnison'] = quest:progressEvent('processEventOffersAfter'),
        },
    },

    -- Each seer speaks once, then has nothing new to say. Mestonnaux answers a
    -- higher-tier section of another quest, so his actions keep the default tier.
    seerPending('Mestonnaux', 'TalkedMestonnaux', 'processEventMestonnauxSpeak',
        bahamut.questPriority.DEFAULT),
    seerHeard('Mestonnaux', 'TalkedMestonnaux', 'processEventMestonnauxSpeakAfter',
        bahamut.questPriority.DEFAULT),

    seerPending('Sybell', 'TalkedSybell', 'processEventSybellSpeak'),
    seerHeard('Sybell', 'TalkedSybell', 'processEventSybellSpeakAfter'),

    seerPending('Nellaure', 'TalkedNellaure', 'processEventNellaureSpeak'),
    seerHeard('Nellaure', 'TalkedNellaure', 'processEventNellaureSpeakAfter'),

    seerPending('Khuma_Moshroca', 'TalkedKhumaMoshroca', 'processEventKhumaSpeak'),
    seerHeard('Khuma_Moshroca', 'TalkedKhumaMoshroca', 'processEventKhumaSpeakAfter'),

    seerPending('Lefwyne', 'TalkedLefwyne', 'processEventLefwyneSpeak'),
    seerHeard('Lefwyne', 'TalkedLefwyne', 'processEventLefwyneSpeakAfter'),

    {
        check = function(player, prog)
            return prog == 243
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Kinnison'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventClear'),
            },

            onFinish =
            {
                ['processEventClear'] = turnInToKinnison,
            },
        },
    },
}

return quest
