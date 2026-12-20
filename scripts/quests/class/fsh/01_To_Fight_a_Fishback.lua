-----------------------------------
-- Quest: To Fight a Fishback
-- Quest ID: 110500
-- Quest Actor: Fsh200
-- Wiki: https://bahamut.miraheze.org/wiki/To_Fight_a_Fishback
-- Seq 0: Maisie's briefing in Limsa Lominsa
-- Seq 1: net five Pixie Remora for Maisie and her reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.fisher.TO_FIGHT_A_FISHBACK)

-- The client reads the remaining count from the first counter to pick Maisie's
-- thanks or her reminder, so it is rewritten before each delivery scene.
quest.counters =
{
    remainingRemora = 0,
    remoraBaseline = 1,
}

quest.rewards =
{
    ['completion:event'] = { exp = 1760, gil = 20000, items = { { itemId = bahamut.item.YEW_FISHING_ROD } } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.FADE_TO_WHITE)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

local requiredRemora = 5

-- Only fish netted after the briefing count.
local function getOwnedRemora(player)
    return player:getItemPackage(bahamut.inventoryLocation.NORMAL):getItemCount(bahamut.item.PIXIE_REMORA)
end

local function getNettedRemora(player, activeQuest)
    return math.max(0, getOwnedRemora(player) - activeQuest:getCounter(quest.counters.remoraBaseline))
end

local function isDeliveryReady(player, prog, activeQuest)
    return getNettedRemora(player, activeQuest) >= requiredRemora
end

local function isDeliveryPending(player, prog, activeQuest)
    return not isDeliveryReady(player, prog, activeQuest)
end

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MAISIE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.toFightAFishback.MAISIE },
    },

    -- The icon follows the catch, so the phase derives its list.
    [1] =
    {
        enpcs = function(player, prog, activeQuest)
            local icon = isDeliveryReady(player, prog, activeQuest) and bahamut.questIcon.PLATE or bahamut.questIcon.MAP
            activeQuest:setENpc(bahamut.enpcClass.MAISIE, icon, true, false, false)
        end,

        markers =
        {
            { marker = bahamut.journalMarker.toFightAFishback.OBJECTIVE,  when = isDeliveryPending },
            { marker = bahamut.journalMarker.toFightAFishback.OBJECTIVE2, when = isDeliveryPending },
            { marker = bahamut.journalMarker.toFightAFishback.OBJECTIVE3, when = isDeliveryPending },
            { marker = bahamut.journalMarker.toFightAFishback.OBJECTIVE4, when = isDeliveryPending },
            { marker = bahamut.journalMarker.toFightAFishback.OBJECTIVE5, when = isDeliveryPending },
            { marker = bahamut.journalMarker.toFightAFishback.MAISIE2,    when = isDeliveryReady },
        },
    },
}

-- The journal lists the live catch, never a stored copy.
quest.getJournalInformation = function(player, activeQuest)
    if quest:getProg(player) ~= 1 then
        return 0, 0, 0, 0, 0
    end

    return math.min(getNettedRemora(player, activeQuest), requiredRemora), 0, 0, 0, requiredRemora
end

local nnmulikaOfferOnTrigger = quest:acceptOffer('processEventNnmulikaStart', 'Fsh200')

local function maisieBriefingOnFinish(player, npc, activeQuest)
    quest:advanceHandler(quest:advance('briefing:maisie', 1,
        {
            [quest.counters.remainingRemora] = requiredRemora,
            [quest.counters.remoraBaseline] = getOwnedRemora(player),
        }))(player, npc, activeQuest)
end

local function maisieDeliveryOnTrigger(player, npc, activeQuest)
    activeQuest:setCounter(quest.counters.remainingRemora,
        math.max(0, requiredRemora - getNettedRemora(player, activeQuest)))
    return quest:progressEvent('processEvent020')
end

local completeForMaisie = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 1 },
        journal = { phase = 1 },
        complete = true,
    })

-- A held run answers only while the player is again a Fisher of the offer level;
-- a class change pauses the quest instead of paying the new active class.
-- A short catch replays the same scene as a reminder and keeps the phase.
local function maisieDeliveryOnFinish(player, npc, activeQuest)
    if not quest:meetsLevelRequirement(player) or not isDeliveryReady(player, nil, activeQuest) then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be rechecked or settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 1) or
        not quest:meetsLevelRequirement(player) or
        not isDeliveryReady(player, nil, activeQuest) then
        return
    end

    if completeForMaisie(player, npc, activeQuest) == 'applied' then
        player:getItemPackage(bahamut.inventoryLocation.NORMAL):removeItem(bahamut.item.PIXIE_REMORA, requiredRemora)
    end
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
            return prog == 0 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Maisie'] = quest:progressEvent('processEvent010'),

            onFinish =
            {
                ['processEvent010'] = maisieBriefingOnFinish,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 1 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Maisie'] = { onTrigger = maisieDeliveryOnTrigger },

            onFinish =
            {
                ['processEvent020'] = maisieDeliveryOnFinish,
            },
        },
    },
}

return quest
