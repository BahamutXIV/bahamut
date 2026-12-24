-----------------------------------
-- Quest: Showdown
-- Quest ID: 110440
-- Quest Actor: Cul200
-- Wiki: https://bahamut.miraheze.org/wiki/Showdown
-- Seq 0: Charlys's cooking challenge in Limsa Lominsa
-- Seq 5: choose Prudentia or Pulmia, cook and deliver the dish, then the rear exit finale
-----------------------------------

local quest = Quest:new(bahamut.quest.class.culinarian.SHOWDOWN)

-- The choice is exclusive: one chef is helped, and only that chef's dish counts.
quest.flags =
{
    ChoseCrust = 0,
    ChosePate = 1,
    DishDelivered = 2,
}

-- Each baseline holds the count of one dish owned at the offer, so only a dish
-- cooked afterwards credits the delivery.
quest.counters =
{
    crustBaseline = 0,
    pateBaseline = 1,
}

quest.rewards =
{
    ['completion:event'] = { exp = 1760, gil = 15000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 5
end

local function isChoicePending(player, prog, activeQuest)
    return not quest:getFlag(activeQuest, 'ChoseCrust') and not quest:getFlag(activeQuest, 'ChosePate')
end

local isDishDelivered = quest:flagCheck('DishDelivered')
local isCrustPending = quest:flagCheck('ChoseCrust', 'DishDelivered')
local isPatePending = quest:flagCheck('ChosePate', 'DishDelivered')

local function isPrudentiaWaiting(player, prog, activeQuest)
    return isChoicePending(player, prog, activeQuest) or isCrustPending(player, prog, activeQuest)
end

local function isPulmiaWaiting(player, prog, activeQuest)
    return isChoicePending(player, prog, activeQuest) or isPatePending(player, prog, activeQuest)
end

local function isCrustCooked(player, activeQuest)
    return bahamut.questItems.countNqAndHq(player, bahamut.item.PIPING_HOT_PIE_CRUST) > activeQuest:getCounter(quest.counters.crustBaseline)
end

local function isPateCooked(player, activeQuest)
    return bahamut.questItems.countNqAndHq(player, bahamut.item.AROMATIC_PATE) > activeQuest:getCounter(quest.counters.pateBaseline)
end

quest.phases =
{
    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.PRUDENTIA,         icon = bahamut.questIcon.MAP,  when = isPrudentiaWaiting },
            { enpc = bahamut.enpcClass.PULMIA,            icon = bahamut.questIcon.MAP,  when = isPulmiaWaiting },
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,             push = isDishDelivered, uniqueId = 'Cul200_Finale_Trigger' },
        },

        markers =
        {
            { marker = bahamut.journalMarker.showdown.PRUDENTIA,  when = isChoicePending },
            { marker = bahamut.journalMarker.showdown.PULMIA,     when = isChoicePending },
            { marker = bahamut.journalMarker.showdown.PRUDENTIA2, when = isCrustPending },
            { marker = bahamut.journalMarker.showdown.PULMIA2,    when = isPatePending },
            { marker = bahamut.journalMarker.showdown.OBJECTIVE,  when = isDishDelivered },
            { marker = bahamut.journalMarker.showdown.PRUDENTIA4, when = isDishDelivered },
        },
    },
}

-- The journal lists the delivery, never a stored copy of the dish.
quest.getJournalInformation = function(player, activeQuest)
    if quest:getProg(player) ~= 5 then
        return 0, 0, 0, 0, 0
    end

    return isDishDelivered(player, nil, activeQuest) and 1 or 0, 0, 0, 0, 1
end

-- Each chef's first talk carries the question, and only a yes picks that chef.
local function newChoiceOnFinish(flag)
    return function(player, npc, activeQuest, eventName, cause, result)
        if result == 1 then
            quest:setFlag(activeQuest, flag, true)
            quest:updateENpcs(player)
        end
    end
end

local function newDeliveryOnTrigger(isCooked, eventName)
    return function(player, npc, activeQuest)
        if isCooked(player, activeQuest) then
            return quest:progressEvent(eventName)
        end

        return nil
    end
end

local function newDeliveryOnFinish(isCooked, itemId)
    return function(player, npc, activeQuest)
        if isCooked(player, activeQuest) then
            bahamut.questItems.removeNqOrHq(player, itemId)
            quest:setFlag(activeQuest, 'DishDelivered', true)
            quest:updateENpcs(player)
        end
    end
end

local completeForPrudentia = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 5 },
        journal = { phase = 5 },
        complete = true,
    })

-- The reward answers only while the player is again a Culinarian of the offer
-- level; a class change pauses the quest instead of paying the new active class.
local function finaleOnFinish(player, npc, activeQuest)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    local progFrom = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not quest:meetsLevelRequirement(player) then
        return
    end

    completeForPrudentia(player, npc, activeQuest)
end

local function acceptFromCharlys(player, npc)
    return quest:sequence(
        quest:event('processEventCharlysStart'):actor(getStaticActor('Cul200')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.class.culinarian.SHOWDOWN) == false then
                return true
            end

            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            -- The challenge opens at once, so the dishes held now are the baselines.
            quest:advance('challenge:opened', { from = 0, to = 5 },
                {
                    [quest.counters.crustBaseline] = bahamut.questItems.countNqAndHq(acceptingPlayer, bahamut.item.PIPING_HOT_PIE_CRUST),
                    [quest.counters.pateBaseline] = bahamut.questItems.countNqAndHq(acceptingPlayer, bahamut.item.AROMATIC_PATE),
                })(acceptingPlayer, 'coroutineComplete')
            return true
        end))
end

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Charlys'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromCharlys,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog, activeQuest)
            return prog == 5 and isChoicePending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Prudentia'] = quest:progressEvent('processEvent015'),
            ['Pulmia'] = quest:progressEvent('processEvent017'),

            onFinish =
            {
                ['processEvent015'] = newChoiceOnFinish('ChoseCrust'),
                ['processEvent017'] = newChoiceOnFinish('ChosePate'),
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 5 and isCrustPending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Prudentia'] = { onTrigger = newDeliveryOnTrigger(isCrustCooked, 'processEvent010') },

            onFinish =
            {
                ['processEvent010'] = newDeliveryOnFinish(isCrustCooked, bahamut.item.PIPING_HOT_PIE_CRUST),
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 5 and isPatePending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Pulmia'] = { onTrigger = newDeliveryOnTrigger(isPateCooked, 'processEvent020') },

            onFinish =
            {
                ['processEvent020'] = newDeliveryOnFinish(isPateCooked, bahamut.item.AROMATIC_PATE),
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 5 and isDishDelivered(player, prog, activeQuest) and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Cul200_Finale_Trigger'] = { onPush = quest:progressEvent('processEvent030') },

            onFinish =
            {
                ['processEvent030'] = finaleOnFinish,
            },
        },
    },
}

return quest
