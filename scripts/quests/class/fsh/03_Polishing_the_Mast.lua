-----------------------------------
-- Quest: Polishing the Mast
-- Quest ID: 110502
-- Quest Actor: Fsh306
-- Wiki: https://bahamut.miraheze.org/wiki/Polishing_the_Mast
-- Seq 0: the stairs at the rear of the guild
-- Seq 5: N'nmulika's timed fish assignment and sale
-- Seq 20: N'nmulika's thanks for the sale
-- Seq 25: the Echoes on Sisipu and Maisie
-- Seq 28: N'nmulika's report and reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.fisher.POLISHING_THE_MAST)

quest.flags =
{
    Assigned = 0,
    EchoedSisipuFirst = 1,
    EchoedSisipuSecond = 2,
    EchoedMaisie = 3,
}

-- The assigned fish is a one-based slot into the fish list, and the baseline
-- holds how many of it were owned at the assignment.
quest.counters =
{
    assignedFish = 0,
    fishBaseline = 1,
}

quest.rewards =
{
    ['fish:sold'] = { gil = 1000 },
    ['completion:event'] = { exp = 4720, gil = 36000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.fisher.THE_BEAST_OF_THE_BARREL)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 28
end

-- The bell length is a server policy, so it stays a tuning value of this quest.
local assignmentBells = 3
local secondsPerBell = 175
local deadlineVar = 'SaleDeadline'

local assignableFish =
{
    bahamut.item.ROTHLYT_OYSTER,
    bahamut.item.NAUTILUS,
    bahamut.item.BIANAQ_BREAM,
    bahamut.item.ASH_TUNA,
    bahamut.item.HAMMERHEAD_SHARK,
}

local function isAssigned(player, activeQuest)
    return quest:getFlag(activeQuest, 'Assigned')
end

local function isAssignmentExpired(player, activeQuest)
    return player:getServerTime() >= quest:getCharVar(player, deadlineVar)
end

-- Only a fish gained after the assignment credits the sale.
local function isFishHeld(player, activeQuest)
    local itemId = assignableFish[activeQuest:getCounter(quest.counters.assignedFish)]
    return itemId ~= nil and bahamut.questItems.countOwned(player, itemId) > activeQuest:getCounter(quest.counters.fishBaseline)
end

local function isSaleReady(player, activeQuest)
    return isAssigned(player, activeQuest) and not isAssignmentExpired(player, activeQuest) and
        isFishHeld(player, activeQuest)
end

local isFirstSisipuEchoPending = quest:flagCheck(nil, 'EchoedSisipuFirst')
local isSecondSisipuEchoPending = quest:flagCheck('EchoedSisipuFirst', 'EchoedSisipuSecond')
local isMaisieEchoPending = quest:flagCheck('EchoedSisipuSecond', 'EchoedMaisie')

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Fsh306_Stairs_Trigger' } },
        markers = { bahamut.journalMarker.polishingTheMast.OBJECTIVE },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NNMULIKA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.polishingTheMast.NNMULIKA },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NNMULIKA, icon = bahamut.questIcon.MAP } },
    },

    [25] =
    {
        enpcs = function(player, prog, activeQuest)
            local enpc = isMaisieEchoPending(player, prog, activeQuest) and bahamut.enpcClass.MAISIE or
                bahamut.enpcClass.SISIPU_EMOTE
            activeQuest:setENpc(enpc, bahamut.questIcon.MAP, true, false, false)
        end,

        markers =
        {
            { marker = bahamut.journalMarker.polishingTheMast.SISIPU,  when = isFirstSisipuEchoPending },
            { marker = bahamut.journalMarker.polishingTheMast.SISIPU2, when = isSecondSisipuEchoPending },
            { marker = bahamut.journalMarker.polishingTheMast.MAISIE,  when = isMaisieEchoPending },
        },
    },

    [28] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NNMULIKA, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.polishingTheMast.NNMULIKA2 },
    },
}

-- The journal lists the live catch and the Echoes seen, never a stored copy.
quest.getJournalInformation = function(player, activeQuest)
    local prog = quest:getProg(player)
    if prog == 5 and isAssigned(player, activeQuest) then
        return isFishHeld(player, activeQuest) and 1 or 0, 0, 0, 0, 1
    elseif prog == 25 then
        local seen = 0
        for _, flag in ipairs({ 'EchoedSisipuFirst', 'EchoedSisipuSecond', 'EchoedMaisie' }) do
            if quest:getFlag(activeQuest, flag) then
                seen = seen + 1
            end
        end

        return seen, 0, 0, 0, 3
    end

    return 0, 0, 0, 0, 0
end

local nnmulikaOfferOnTrigger = quest:acceptOffer('processEventNnmulikaStart', 'Fsh306')

-- The briefing names the fish, so the slot is rolled before it and kept until the assignment lapses.
local function rollAssignedFish(activeQuest)
    local slot = activeQuest:getCounter(quest.counters.assignedFish)
    if slot == 0 then
        slot = math.random(#assignableFish)
        activeQuest:setCounter(quest.counters.assignedFish, slot)
    end

    return slot
end

-- A part-spent bell counts as a whole one.
local function bellsRemaining(player)
    return math.ceil((quest:getCharVar(player, deadlineVar) - player:getServerTime()) / secondsPerBell)
end

-- The deadline is stored once, so a reload never extends it.
local function nnmulikaAssignmentOnFinish(player, npc, activeQuest)
    local slot = rollAssignedFish(activeQuest)
    activeQuest:setCounter(quest.counters.fishBaseline, bahamut.questItems.countOwned(player, assignableFish[slot]))
    quest:setCharVar(player, deadlineVar, player:getServerTime() + assignmentBells * secondsPerBell)
    quest:setFlag(activeQuest, 'Assigned', true)
end

local function nnmulikaExpiryOnFinish(player, npc, activeQuest)
    quest:setFlag(activeQuest, 'Assigned', false)
    activeQuest:setCounter(quest.counters.assignedFish, 0)
    quest:setCharVar(player, deadlineVar, 0)
end

local function nnmulikaSaleOnTrigger(player, npc, activeQuest)
    if not isAssigned(player, activeQuest) then
        return quest:progressEvent('processEvent015', rollAssignedFish(activeQuest))
    elseif isAssignmentExpired(player, activeQuest) then
        return quest:progressEvent('processEvent015_2')
    elseif isSaleReady(player, activeQuest) then
        return quest:progressEvent('processEvent016')
    end

    return quest:progressEvent('processEvent015_3',
        activeQuest:getCounter(quest.counters.assignedFish), bellsRemaining(player))
end

-- Intermediate transitions skip reward admission, so a full wallet keeps the fish here.
local function nnmulikaSaleOnFinish(player, npc, activeQuest)
    -- The scene takes time, so the sale is checked again against the clock.
    if not isSaleReady(player, activeQuest) then
        return
    end

    if bahamut.questReward.check(player, quest.rewards['fish:sold']) ~= bahamut.invError.SUCCESS then
        return
    end

    local itemId = assignableFish[activeQuest:getCounter(quest.counters.assignedFish)]
    if quest:advanceHandler(quest:advance('fish:sold', 20))(player, npc, activeQuest) == 'applied' then
        player:getItemPackage(bahamut.inventoryLocation.NORMAL):removeItem(itemId, 1)
        quest:setCharVar(player, deadlineVar, 0)
    end
end

-- Each Echo asks first, and only a yes counts.
local function newEchoOnFinish(flag)
    return function(player, npc, activeQuest, eventName, cause, result)
        if result == 1 then
            quest:setFlag(activeQuest, flag, true)
            activeQuest:updateENpcs()
        end
    end
end

local function maisieEchoOnFinish(player, npc, activeQuest, eventName, cause, result)
    if result == 1 then
        quest:setFlag(activeQuest, 'EchoedMaisie', true)
        quest:advanceHandler(quest:advance('echoes:watched', 28))(player, npc, activeQuest)
    end
end

local completeForNnmulika = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 28 },
        journal = { phase = 28 },
        complete = true,
    })

-- The report answers only while the player is again a Fisher of the offer level;
-- a class change pauses the quest instead of paying the new active class.
local function nnmulikaReportOnFinish(player, npc, activeQuest)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    local progFrom = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not quest:meetsLevelRequirement(player) then
        return
    end

    completeForNnmulika(player, npc, activeQuest)
end

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nnmulika'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = nnmulikaOfferOnTrigger,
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
            ['Fsh306_Stairs_Trigger'] = { onPush = quest:progressEvent('processEvent010') },

            onFinish =
            {
                ['processEvent010'] = quest:advanceOnFinish('stairs:climbed', 5),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nnmulika'] = { onTrigger = nnmulikaSaleOnTrigger },

            onFinish =
            {
                ['processEvent015'] = nnmulikaAssignmentOnFinish,
                ['processEvent015_2'] = nnmulikaExpiryOnFinish,
                ['processEvent016'] = nnmulikaSaleOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nnmulika'] = quest:progressEvent('processEvent030'),

            onFinish =
            {
                ['processEvent030'] = quest:advanceOnFinish('sale:thanked', 25),
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 25 and isFirstSisipuEchoPending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Sisipu'] = quest:progressEvent('processEvent040'),

            onFinish =
            {
                ['processEvent040'] = newEchoOnFinish('EchoedSisipuFirst'),
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 25 and isSecondSisipuEchoPending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Sisipu'] = quest:progressEvent('processEvent050'),

            onFinish =
            {
                ['processEvent050'] = newEchoOnFinish('EchoedSisipuSecond'),
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 25 and isMaisieEchoPending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Maisie'] = quest:progressEvent('processEvent060'),

            onFinish =
            {
                ['processEvent060'] = maisieEchoOnFinish,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 28 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Nnmulika'] = quest:progressEvent('processEvent070'),

            onFinish =
            {
                ['processEvent070'] = nnmulikaReportOnFinish,
            },
        },
    },
}

return quest
