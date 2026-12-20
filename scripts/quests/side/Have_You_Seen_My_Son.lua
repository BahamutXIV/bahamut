-----------------------------------
-- Quest: Have You Seen My Son
-- Quest ID: 110640
-- Quest Actor: Etc1l7
-- Wiki: https://bahamut.miraheze.org/wiki/Have_You_Seen_My_Son
-- Seq 0: Hear the boy's trail from Yuyubesu in Ul'dah
-- Seq 1: Put down the bomb embers
-- Seq 2: Report the cull to Yuyubesu
-- Seq 3: Carry the news to Hildie
-- Seq 4: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.HAVE_YOU_SEEN_MY_SON)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 3040,
        items = { { itemId = bahamut.item.STEEL_CHAINMAIL } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 3
end

-- The keepsake the embers drop; the objective counts kills, not pickups.
local embersWanted = 8

quest.onAbandonQuest = function(player)
    local imania = getWorldManager():getActorInWorldByUniqueId('Imania')
    if imania ~= nil and quest.canAcceptQuest(player) then
        imania:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    local yuyubesu = getWorldManager():getActorInWorldByUniqueId('Yuyubesu')
    if yuyubesu ~= nil then
        yuyubesu:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end

    local hildie = getWorldManager():getActorInWorldByUniqueId('Hildie')
    if hildie ~= nil then
        hildie:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- The counter tops out one kill early: the last ember is the transition itself,
-- which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 1 and bnpcClassId == bahamut.bnpcClass.BOMB_EMBER then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= embersWanted then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 1, to = 2 },
                    journal =
                    {
                        phase = 2,
                        counters = { [0] = embersWanted },
                    },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromImania = quest:acceptOffer('processEventImaniaStart', 'Etc1l7')

-- Yuyubesu speaks as the static quest actor rather than through the owned-quest
-- handle, and his lines carry the kill tally, so these actions stay hand-written.
local function askYuyubesuForTheTrail()
    return quest:event('processEventYuyubesuStart', 0, embersWanted):actor(getStaticActor('Etc1l7'))
end

local function askYuyubesuAgain()
    return quest:event('processEventYuyubesuFree', 0, embersWanted):actor(getStaticActor('Etc1l7'))
end

local function reportToYuyubesu()
    return quest:event('processEventYuyubesuAfter', 0, embersWanted):actor(getStaticActor('Etc1l7'))
end

local beginTheSearch = quest:transition(
    {
        milestone = 'intro:event',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local handOffToHildie = quest:transition(
    {
        milestone = 'objectives:handoff',
        prog = { to = 3 },
        journal = { phase = 3 },
    })

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 4 },
        journal = { phase = 4 },
    })

-- Each action clears the marker on the NPC the event ran on, so the handlers keep
-- that NPC rather than looking the actor up again.
local function startTheSearch(player, npc)
    if beginTheSearch(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local function sendOnToHildie(player, npc)
    if handOffToHildie(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToHildie = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Imania'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromImania,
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

        [bahamut.zone.ULDAH_209] =
        {
            ['Yuyubesu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = askYuyubesuForTheTrail,
            },

            onFinish =
            {
                ['processEventYuyubesuStart'] = startTheSearch,
            },
        },

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Imania'] = quest:progressEvent('processEventImaniaFree'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Yuyubesu'] = { onTrigger = askYuyubesuAgain },
        },
    },

    {
        check = function(player, prog)
            return prog == 2
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Yuyubesu'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = reportToYuyubesu,
            },

            onFinish =
            {
                ['processEventYuyubesuAfter'] = sendOnToHildie,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 3
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Hildie'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventHildie'),
            },

            onFinish =
            {
                ['processEventHildie'] = turnInToHildie,
            },
        },

        [bahamut.zone.ULDAH_209] =
        {
            ['Yuyubesu'] = quest:progressEvent('processEventYuyubesuAfterFree'),
        },
    },
}

return quest
