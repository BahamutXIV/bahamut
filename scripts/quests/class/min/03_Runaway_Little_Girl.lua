-----------------------------------
-- Quest: Runaway Little Girl
-- Quest ID: 110462
-- Quest Actor: Min306
-- Wiki: https://bahamut.miraheze.org/wiki/Runaway_Little_Girl
-- Seq 0: Momodi's inquiry at the Quicksand
-- Seq 5: the mirage viewpoint in Central Thanalan
-- Seq 10: Nenekko at the western Thanalan border
-- Seq 13: the escort west with a pair of digs at each of three stops
-- Seq 15: Nenekko's farewell at the Vesper Bay docks and the report to the twins by linkpearl
-- Seq 20: Linette's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.miner.RUNAWAY_LITTLE_GIRL)

-- One flag per pit, each dug once.
quest.flags =
{
    DugStop1A = 0,
    DugStop1B = 1,
    DugStop2A = 2,
    DugStop2B = 3,
    DugStop3A = 4,
    DugStop3B = 5,
}

quest.rewards =
{
    ['momodi:inquiry'] = { npcLinkshells = { bahamut.npcLinkshell.AMAJINA_SONS_MINERAL_CONCERN } },
    ['completion:event'] = { exp = 4720, gil = 36000, commands = { bahamut.action.MASTER_OF_ROCK } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.miner.LITTLE_SABOTEURS)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 20
end

-- Stops open in order, so a pit only answers once every earlier stop is dug.
local stopPits =
{
    { 'DugStop1A', 'DugStop1B' },
    { 'DugStop2A', 'DugStop2B' },
    { 'DugStop3A', 'DugStop3B' },
}

-- One trigger row per dig site, so the sites never arm another quest's trigger.
local function digRows()
    local rows = {}
    for _, name in ipairs({ 'Min306_Dig_S1A', 'Min306_Dig_S1B', 'Min306_Dig_S2A', 'Min306_Dig_S2B', 'Min306_Dig_S3A', 'Min306_Dig_S3B' }) do
        rows[#rows + 1] =
        {
            enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER,
            icon = bahamut.questIcon.HIDE,
            talk = false,
            push = true,
            uniqueId = name,
        }
    end

    return rows
end

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MOMODI, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.runawayLittleGirl.MOMODI },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Min306_Sildih_View' } },
        markers = { bahamut.journalMarker.runawayLittleGirl.OBJECTIVE },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NENEKKO, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.runawayLittleGirl.OBJECTIVE2 },
    },

    -- The docks marker guides the escort, and the stops have no markers of their own.
    [13] =
    {
        enpcs = digRows(),
        markers = { bahamut.journalMarker.runawayLittleGirl.OBJECTIVE3 },
    },

    [15] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NENEKKO, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.runawayLittleGirl.OBJECTIVE3 },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LINETTE, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.runawayLittleGirl.LINETTE },
    },
}

-- The read has no text row to show, so it only closes the glow.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    if from == bahamut.npcLinkshell.AMAJINA_SONS_MINERAL_CONCERN and quest:getProg(player) == 15 then
        activeQuest:endOfNpcLsMsgs()
        quest:transition(player,
            {
                milestone = 'pearl:reported',
                prog = { from = 15, to = 20 },
                journal = { phase = 20 },
                cause = 'coroutineComplete',
            })
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

local function isStopOpen(activeQuest, stop)
    for earlier = 1, stop - 1 do
        for _, flag in ipairs(stopPits[earlier]) do
            if not quest:getFlag(activeQuest, flag) then
                return false
            end
        end
    end

    return true
end

-- The pit being dug is assumed dug, since its own write may not be readable yet.
local function areOtherPitsDug(activeQuest, digging)
    for _, pits in ipairs(stopPits) do
        for _, flag in ipairs(pits) do
            if flag ~= digging and not quest:getFlag(activeQuest, flag) then
                return false
            end
        end
    end

    return true
end

-- Digging the last pit plays the docks scene, and any pit replays it until it finishes.
local function newPitOnPush(stop, flag)
    return function(player, npc, activeQuest)
        if not quest:getFlag(activeQuest, flag) then
            if not isStopOpen(activeQuest, stop) then
                return nil
            end

            quest:setFlag(activeQuest, flag, true)
        end

        if areOtherPitsDug(activeQuest, flag) then
            return quest:progressEvent('processEvent030')
        end

        return nil
    end
end

local nenekkoBorderOnTrigger = quest:advanceAndEnd('border:met', 13)

local function nenekkoDocksOnFinish(player, npc, activeQuest)
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.AMAJINA_SONS_MINERAL_CONCERN)
end

local completeForLinette = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 20 },
        journal = { phase = 20 },
        complete = true,
    })

local function linetteRewardOnFinish(player, npc, activeQuest)
    -- The reward answers only while the player is again a Miner of the offer
    -- level; a class change pauses the quest instead of paying the new active class.
    if not quest:meetsLevelRequirement(player) then
        return
    end

    local progFrom = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not quest:meetsLevelRequirement(player) then
        return
    end

    completeForLinette(player, npc, activeQuest)
end

local acceptFromLinette = quest:acceptOffer('processEventLinetteStart', 'Min306')

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH_209] =
        {
            ['Linette'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromLinette,
            },
        },
    },
}

quest.sections =
{
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] = quest:progressEvent('processEvent013'),

            onFinish =
            {
                ['processEvent013'] = quest:advanceOnFinish('momodi:inquiry', 5),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Min306_Sildih_View'] = { onPush = quest:progressEvent('processEvent020') },

            onFinish =
            {
                ['processEvent020'] = quest:advanceOnFinish('sildih:viewed', 10),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Min306_Nenekko_Border'] = { onTrigger = nenekkoBorderOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 13
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Min306_Dig_S1A'] = { onPush = newPitOnPush(1, 'DugStop1A') },
            ['Min306_Dig_S1B'] = { onPush = newPitOnPush(1, 'DugStop1B') },
            ['Min306_Dig_S2A'] = { onPush = newPitOnPush(2, 'DugStop2A') },
            ['Min306_Dig_S2B'] = { onPush = newPitOnPush(2, 'DugStop2B') },
            ['Min306_Dig_S3A'] = { onPush = newPitOnPush(3, 'DugStop3A') },
            ['Min306_Dig_S3B'] = { onPush = newPitOnPush(3, 'DugStop3B') },

            onFinish =
            {
                ['processEvent030'] = quest:advanceOnFinish('docks:aftermath', 15),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Min306_Nenekko_Docks'] = quest:progressEvent('processEvent035'),

            onFinish =
            {
                ['processEvent035'] = nenekkoDocksOnFinish,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 20 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Linette'] = quest:progressEvent('processEvent040'),

            onFinish =
            {
                ['processEvent040'] = linetteRewardOnFinish,
            },
        },
    },
}

return quest
