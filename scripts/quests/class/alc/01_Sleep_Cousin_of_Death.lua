-----------------------------------
-- Quest: Sleep, Cousin of Death
-- Quest ID: 110420
-- Quest Actor: Alc200
-- Wiki: https://bahamut.miraheze.org/wiki/Sleep,_Cousin_of_Death
-- Seq 0: Nomomo's Mummified Mole in Central Thanalan
-- Seq 5: synthesize a Potent Medication and show it to Nogeloix
-- Seq 7: S'lyhhia takes the medicine
-- Seq 10: S'lyhhia's ward
-- Seq 15: Nogeloix's report
-----------------------------------

local quest = Quest:new(bahamut.quest.class.alchemist.SLEEP_COUSIN_OF_DEATH)

-- The baseline holds the medications owned at the Mole grant, so only a
-- medication made afterwards counts as the synthesis.
quest.counters =
{
    medicationBaseline = 0,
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
    return quest:getProg(player) >= 15
end

local function isMedicationMade(player, prog, activeQuest)
    return bahamut.questItems.countNqAndHq(player, bahamut.item.POTENT_MEDICATION) > activeQuest:getCounter(quest.counters.medicationBaseline)
end

local function isMedicationHeld(player)
    return bahamut.questItems.countNqAndHq(player, bahamut.item.POTENT_MEDICATION) > 0
end

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NOMOMO, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.sleepCousinOfDeath.NOMOMO },
    },

    -- Nomomo stays listed so a lost Mole can be fetched again.
    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.NOGELOIX, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.NOMOMO,
        },

        markers = { bahamut.journalMarker.sleepCousinOfDeath.NOGELOIX },
    },

    [7] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SLYHHIA, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.NOMOMO,
        },

        markers = { bahamut.journalMarker.sleepCousinOfDeath.SLYHHIA },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SLYHHIA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.sleepCousinOfDeath.OBJECTIVE },
    },

    [15] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NOGELOIX, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.sleepCousinOfDeath.NOGELOIX2 },
    },
}

-- The journal lists the live medication, never a stored copy.
quest.getJournalInformation = function(player, activeQuest)
    if quest:getProg(player) ~= 5 then
        return 0, 0, 0, 0, 0
    end

    return isMedicationMade(player, nil, activeQuest) and 1 or 0, 0, 0, 0, 1
end

local function grantMummifiedMole(player)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM,
        bahamut.messageType.SYSTEM, bahamut.item.MUMMIFIED_MOLE)
    player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(bahamut.item.MUMMIFIED_MOLE, 1, 1)
end

-- The Mole is a normal-package item that the client announces as a key item, so
-- the first grant checks room here and keeps its own message.
local moleReward = { items = { { itemId = bahamut.item.MUMMIFIED_MOLE } } }

local function nomomoGrantOnFinish(player, npc, activeQuest)
    if bahamut.questReward.check(player, moleReward) ~= bahamut.invError.SUCCESS then
        return
    end

    local baseline = { [quest.counters.medicationBaseline] = bahamut.questItems.countNqAndHq(player, bahamut.item.POTENT_MEDICATION) }
    if quest:advanceHandler(quest:advance('mole:granted', 5, baseline))(player, npc, activeQuest) == 'applied' then
        grantMummifiedMole(player)
    end
end

-- A second grant only follows a total loss: no Mole and no medication made.
local function nomomoReminderOnFinish(player, npc, activeQuest)
    if bahamut.questItems.countNqAndHq(player, bahamut.item.MUMMIFIED_MOLE) == 0 and not isMedicationMade(player, nil, activeQuest) then
        grantMummifiedMole(player)
    end
end

local function nogeloixInspectionOnTrigger(player, npc, activeQuest)
    if isMedicationMade(player, nil, activeQuest) then
        return quest:progressEvent('processEvent015')
    end

    return nil
end

-- The inspection keeps the medication for S'lyhhia.
local function nogeloixInspectionOnFinish(player, npc, activeQuest)
    if isMedicationMade(player, nil, activeQuest) then
        quest:advanceHandler(quest:advance('medication:shown', 7))(player, npc, activeQuest)
    end
end

local function slyhhiaHandoffOnTrigger(player, npc, activeQuest)
    if isMedicationHeld(player) then
        return quest:progressEvent('processEvent015_6')
    end

    return nil
end

-- Only a yes to the handoff question gives the medicine away.
local function slyhhiaHandoffOnFinish(player, npc, activeQuest, eventName, cause, result)
    if result == 1 and isMedicationHeld(player) and
        quest:advanceHandler(quest:advance('medicine:handed', 10))(player, npc, activeQuest) == 'applied' then
        bahamut.questItems.removeNqOrHq(player, bahamut.item.POTENT_MEDICATION)
    end
end

local completeForNogeloix = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 15 },
        journal = { phase = 15 },
        complete = true,
    })

-- The report answers only while the player is again an Alchemist of the offer
-- level; a class change pauses the quest instead of paying the new active class.
local function nogeloixReportOnFinish(player, npc, activeQuest)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    local progFrom = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not quest:meetsLevelRequirement(player) then
        return
    end

    completeForNogeloix(player, npc, activeQuest)
end

local acceptFromNogeloix = quest:acceptOffer('processEventNogeloixStart', 'Alc200')

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH_209] =
        {
            ['Nogeloix'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromNogeloix,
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
            ['Nomomo'] = quest:progressEvent('processEvent010'),

            onFinish =
            {
                ['processEvent010'] = nomomoGrantOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5 or prog == 7
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Nomomo'] = quest:progressEvent('processEvent010'),

            onFinish =
            {
                ['processEvent010'] = nomomoReminderOnFinish,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Nogeloix'] = { onTrigger = nogeloixInspectionOnTrigger },

            onFinish =
            {
                ['processEvent015'] = nogeloixInspectionOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 7
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Slyhhia'] = { onTrigger = slyhhiaHandoffOnTrigger },

            onFinish =
            {
                ['processEvent015_6'] = slyhhiaHandoffOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Slyhhia'] = quest:progressEvent('processEvent020'),

            onFinish =
            {
                ['processEvent020'] = quest:advanceOnFinish('ward:entered', 15),
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 15 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Nogeloix'] = quest:progressEvent('processEvent030'),

            onFinish =
            {
                ['processEvent030'] = nogeloixReportOnFinish,
            },
        },
    },
}

return quest
