-----------------------------------
-- Quest: A Piece of History
-- Quest ID: 110460
-- Quest Actor: Min200
-- Wiki: https://bahamut.miraheze.org/wiki/A_Piece_of_History
-- Seq 0: Z'ssapa's briefing in Central Thanalan
-- Seq 5: Z'ssapa's list of finds
-- Seq 7: mine the Sheep's-eye, Petrified Wood, and Ewer Fragment for Z'ssapa's appraisal
-- Seq 25: Linette's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.miner.A_PIECE_OF_HISTORY)

-- Each baseline holds the count of one find owned at the briefing, so only
-- finds gained afterwards credit the objective.
quest.counters =
{
    sheepsEyeBaseline = 0,
    petrifiedWoodBaseline = 1,
    ewerFragmentBaseline = 2,
}

quest.rewards =
{
    ['completion:event'] = { exp = 1760, gil = 20000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.FADE_TO_WHITE)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 25
end

-- Every Thanalan mining pool carries all three finds, so the order never matters.
local finds =
{
    { itemId = bahamut.item.SHEEPS_EYE,     baseline = quest.counters.sheepsEyeBaseline },
    { itemId = bahamut.item.PETRIFIED_WOOD, baseline = quest.counters.petrifiedWoodBaseline },
    { itemId = bahamut.item.EWER_FRAGMENT,  baseline = quest.counters.ewerFragmentBaseline },
}

local function isFindHeld(player, activeQuest, find)
    return bahamut.questItems.countOwned(player, find.itemId) > activeQuest:getCounter(find.baseline)
end

local function areAllFindsHeld(player, prog, activeQuest)
    for _, find in ipairs(finds) do
        if not isFindHeld(player, activeQuest, find) then
            return false
        end
    end

    return true
end

local function areFindsMissing(player, prog, activeQuest)
    return not areAllFindsHeld(player, prog, activeQuest)
end

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ZSSAPA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.aPieceOfHistory.ZSSAPA },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.ZSSAPA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.aPieceOfHistory.ZSSAPA },
    },

    -- The icon follows the finds, so the phase derives its list.
    [7] =
    {
        enpcs = function(player, prog, activeQuest)
            local icon = areAllFindsHeld(player, prog, activeQuest) and bahamut.questIcon.PLATE or bahamut.questIcon.MAP
            activeQuest:setENpc(bahamut.enpcClass.ZSSAPA, icon, true, false, false)
        end,

        markers =
        {
            { marker = bahamut.journalMarker.aPieceOfHistory.OBJECTIVE,  when = areFindsMissing },
            { marker = bahamut.journalMarker.aPieceOfHistory.OBJECTIVE2, when = areFindsMissing },
            { marker = bahamut.journalMarker.aPieceOfHistory.OBJECTIVE3, when = areFindsMissing },
            { marker = bahamut.journalMarker.aPieceOfHistory.ZSSAPA2,    when = areAllFindsHeld },
        },
    },

    [25] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LINETTE, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.aPieceOfHistory.LINETTE },
    },
}

-- The journal lists each find from the live count, never from a stored copy.
quest.getJournalInformation = function(player, activeQuest)
    if quest:getProg(player) ~= 7 then
        return 0, 0, 0, 0, 0
    end

    return isFindHeld(player, activeQuest, finds[1]) and 1 or 0,
        isFindHeld(player, activeQuest, finds[2]) and 1 or 0,
        isFindHeld(player, activeQuest, finds[3]) and 1 or 0,
        0,
        #finds
end

local acceptFromLinette = quest:acceptOffer('processEventLinetteStart', 'Min200')

local function zssapaBriefingOnFinish(player, npc, activeQuest)
    local baselines = {}
    for _, find in ipairs(finds) do
        baselines[find.baseline] = bahamut.questItems.countOwned(player, find.itemId)
    end

    quest:advanceHandler(quest:advance('briefing:twins', 5, baselines))(player, npc, activeQuest)
end

local function zssapaAppraisalOnFinish(player, npc, activeQuest)
    if not areAllFindsHeld(player, nil, activeQuest) then
        return
    end

    if quest:advanceHandler(quest:advance('appraisal:finds', 25))(player, npc, activeQuest) == 'applied' then
        for _, find in ipairs(finds) do
            player:getItemPackage(bahamut.inventoryLocation.NORMAL):removeItem(find.itemId, 1)
        end
    end
end

local completeForLinette = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 25 },
        journal = { phase = 25 },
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
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Z_Ssapa'] = quest:progressEvent('processEvent010'),

            onFinish =
            {
                ['processEvent010'] = zssapaBriefingOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Z_Ssapa'] = quest:sequence(
                quest:progressEvent('processEvent015_1'),
                quest:progressEvent('processEvent015_2')),

            onFinish =
            {
                ['processEvent015_2'] = quest:advanceOnFinish('list:finds', 7),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 7
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Z_Ssapa'] = quest:progressEvent('processEvent020'),

            onFinish =
            {
                ['processEvent020'] = zssapaAppraisalOnFinish,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 25 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Linette'] = quest:progressEvent('processEvent050'),

            onFinish =
            {
                ['processEvent050'] = linetteRewardOnFinish,
            },
        },
    },
}

return quest
