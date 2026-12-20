-----------------------------------
-- Quest: The Customer Comes First
-- Quest ID: 110679
-- Quest Actor: Etc1u4
-- Wiki: https://bahamut.miraheze.org/wiki/The_Customer_Comes_First
-- Seq 0: Carry Cahernaut's order to Haldberk
-- Seq 1: Cull eight of the Stormcry crew
-- Seq 2: Report the cull back to Haldberk
-- Seq 3: Turned in
-----------------------------------

local quest = Quest:new(bahamut.quest.side.THE_CUSTOMER_COMES_FIRST)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 2661,
        items = { { itemId = bahamut.item.MYTHRIL_SPECTACLES } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 2
end

quest.OBJECTIVE_AMOUNT = 8

quest.onAbandonQuest = function(player)
    local cahernaut = getWorldManager():getActorInWorldByUniqueId('Cahernaut')
    local haldberk = getWorldManager():getActorInWorldByUniqueId('Haldberk')

    if cahernaut ~= nil and quest.canAcceptQuest(player) then
        cahernaut:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if haldberk ~= nil then
        haldberk:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local function isStormcryCrew(bnpcClassId)
    return bnpcClassId == bahamut.bnpcClass.STORMCRY_QUARTERMASTER or
        bnpcClassId == bahamut.bnpcClass.STORMCRY_BOATSWAIN or
        bnpcClassId == bahamut.bnpcClass.STORMCRY_POWDER_MONKEY
end

-- The counter tops out one kill early: the last pirate is the transition itself,
-- which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 1 and isStormcryCrew(bnpcClassId) then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= quest.OBJECTIVE_AMOUNT then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 1, to = 2 },
                    journal = { phase = 2, counters = { [0] = quest.OBJECTIVE_AMOUNT } },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromCahernaut = quest:acceptOffer('processEventCahernautStart', 'Etc1u4')

local takeTheOrder = quest:transition(
    {
        milestone = 'phase:handoff',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 3 },
        journal = { phase = 3 },
    })

local function acceptTheOrder(player, npc)
    if takeTheOrder(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToHaldberk = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Cahernaut'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromCahernaut,
            },
        },
    },
}

-- Haldberk also answers a higher-tier section of another Limsa quest, so these
-- actions keep the default tier rather than taking the active tier the literal
-- would give them.
quest.sections =
{
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Cahernaut'] = quest:progressEvent('processEventCahernautFollow'),
        },

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Haldberk'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent005_1', quest.OBJECTIVE_AMOUNT),
            },

            onFinish =
            {
                ['processEvent005_1'] = acceptTheOrder,
            },
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Cahernaut'] = quest:progressEvent('processEvent005Cahernaut'),
        },

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Haldberk'] = quest:progressEvent('processEvent005_1Follow'),
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 2
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Haldberk'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010_1'),
            },

            onFinish =
            {
                ['processEvent010_1'] = turnInToHaldberk,
            },
        },
    },
}

return quest
