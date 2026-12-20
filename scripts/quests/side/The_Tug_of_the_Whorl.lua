-----------------------------------
-- Quest: The Tug of the Whorl
-- Quest ID: 110653
-- Quest Actor: Etc3l0
-- Wiki: https://bahamut.miraheze.org/wiki/The_Tug_of_the_Whorl
-- Seq 0: Sound out the five informants for Ginnade
-- Seq 1: Report back to Ginnade
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.THE_TUG_OF_THE_WHORL)

quest.flags =
{
    TalkedZonggo = 0,
    TalkedWhahtoa = 1,
    TalkedFerdillaix = 2,
    TalkedFrailoise = 3,
    TalkedArnegis = 4,
}

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 200,
        items = { { itemId = bahamut.item.DODOSKIN_POT_HELM } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

-- The informants Ginnade names, in journal order; the objective is done once
-- every one of them has been sounded out.
local informantFlags =
{
    'TalkedZonggo',
    'TalkedWhahtoa',
    'TalkedFerdillaix',
    'TalkedFrailoise',
    'TalkedArnegis',
}

quest.onAbandonQuest = function(player)
    local ginnade = getWorldManager():getActorInWorldByUniqueId('Ginnade')
    if ginnade ~= nil and quest.canAcceptQuest(player) then
        ginnade:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

local function hasAllInformantsTalked(player)
    for _, flag in ipairs(informantFlags) do
        if not quest:getFlag(player, flag) then
            return false
        end
    end

    return true
end

local acceptFromGinnade = quest:acceptOffer('processEventGinnadeStart', 'Etc3l0')

local completeSoundings = quest:transition(
    {
        milestone = 'objectives:complete',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

-- The section that routed here matched on the informant still being unheard, so
-- the action records the answer and only then asks whether the last one is in.
local function recordInformant(flag)
    return function(player, npc)
        quest:setFlag(player, flag, true)
        if hasAllInformantsTalked(player) then
            completeSoundings(player)
        end

        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToGinnade = quest:turnIn(advanceToCompletion)

-- Every informant answers the same two actions, so the sections literal states
-- them per informant rather than repeating the shape ten times.
local function informantPending(npcName, flag, speakEvent, priority)
    return
    {
        priority = priority,

        check = function(player, prog)
            return prog == 0 and not quest:getFlag(player, flag)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            [npcName] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent(speakEvent),
            },

            onFinish =
            {
                [speakEvent] = recordInformant(flag),
            },
        },
    }
end

local function informantAnswered(npcName, flag, afterEvent, priority)
    return
    {
        priority = priority,

        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, flag)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            [npcName] = quest:progressEvent(afterEvent),
        },
    }
end

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Ginnade'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromGinnade,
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
            ['Ginnade'] = quest:progressEvent('followEvent005'),
        },
    },

    -- Each informant answers once, then has nothing new to say. Ferdillaix also
    -- answers a higher-tier section of another Limsa quest, so his pair keeps
    -- the default tier rather than taking the active tier the literal would give.
    informantPending('Zonggo', 'TalkedZonggo', 'processEvent010'),
    informantAnswered('Zonggo', 'TalkedZonggo', 'followEvent010'),

    informantPending('Whahtoa', 'TalkedWhahtoa', 'processEvent020'),
    informantAnswered('Whahtoa', 'TalkedWhahtoa', 'followEvent020'),

    informantPending('Ferdillaix', 'TalkedFerdillaix', 'processEvent030',
        bahamut.questPriority.DEFAULT),
    informantAnswered('Ferdillaix', 'TalkedFerdillaix', 'followEvent030',
        bahamut.questPriority.DEFAULT),

    informantPending('Frailoise', 'TalkedFrailoise', 'processEvent040'),
    informantAnswered('Frailoise', 'TalkedFrailoise', 'followEvent040'),

    informantPending('Arnegis', 'TalkedArnegis', 'processEvent050'),
    informantAnswered('Arnegis', 'TalkedArnegis', 'followEvent050'),

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Ginnade'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent060'),
            },

            onFinish =
            {
                ['processEvent060'] = turnInToGinnade,
            },
        },
    },
}

return quest
