-----------------------------------
-- Quest: Something in the Soup
-- Quest ID: 110442
-- Quest Actor: Cul306
-- Wiki: https://bahamut.miraheze.org/wiki/Something_in_the_Soup
-- Seq 0: Prudentia's request in Limsa Lominsa
-- Seq 5: the first Echo, Charlys's lead, the 6-4 statue, and the bethel Echo
-- Seq 10: Gerulf's meat, R'sushmo's spice, and Frailoise's recipe
-- Seq 15: synthesize the Foulbelly Meatball
-- Seq 20: synthesize the Devilbelly Meatball
-- Seq 25: deliver the Devilbelly Meatball down the ramp
-- Seq 30: the 6-4 chase and Charlys's finale
-----------------------------------

local quest = Quest:new(bahamut.quest.class.culinarian.SOMETHING_IN_THE_SOUP)

quest.flags =
{
    Echoed = 0,
    Led = 1,
    AtStatue = 2,
    MeatGiven = 3,
    SpiceGiven = 4,
    RecipeLearned = 5,
    Chased = 6,
}

-- Each baseline holds the count of one meatball owned at the offer, so only a
-- meatball cooked afterwards credits the synthesis.
quest.counters =
{
    foulbellyBaseline = 0,
    devilbellyBaseline = 1,
}

quest.rewards =
{
    ['completion:event'] = { exp = 4720, gil = 36000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.culinarian.MYSTERY_OF_THE_GASTRONOME_GONE_HOME)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 30
end

-- Two Devilshrooms feed the Devilbelly recipe.
local DEVILSHROOMS_NEEDED = 2

local function grantItem(player, itemId, count)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM,
        bahamut.messageType.SYSTEM, itemId)
    player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(itemId, count, 1)
end

local function isFoulbellyCooked(player, activeQuest)
    return bahamut.questItems.countNqAndHq(player, bahamut.item.FOULBELLY_MEATBALL) > activeQuest:getCounter(quest.counters.foulbellyBaseline)
end

local function isDevilbellyCooked(player, activeQuest)
    return bahamut.questItems.countNqAndHq(player, bahamut.item.DEVILBELLY_MEATBALL) > activeQuest:getCounter(quest.counters.devilbellyBaseline)
end

local isEchoPending = quest:flagCheck(nil, 'Echoed')
local isLeadPending = quest:flagCheck('Echoed', 'Led')
local isStatuePending = quest:flagCheck('Led', 'AtStatue')
local isLeadDone = quest:flagCheck('Led')
local isStatueReached = quest:flagCheck('AtStatue')
local isMeatPending = quest:flagCheck(nil, 'MeatGiven')
local isSpicePending = quest:flagCheck(nil, 'SpiceGiven')
local isRecipePending = quest:flagCheck(nil, 'RecipeLearned')
local isChasePending = quest:flagCheck(nil, 'Chased')
local isChased = quest:flagCheck('Chased')

local function countGrants(activeQuest)
    local done = 0
    for _, flag in ipairs({ 'MeatGiven', 'SpiceGiven', 'RecipeLearned' }) do
        if quest:getFlag(activeQuest, flag) then
            done = done + 1
        end
    end

    return done
end

-- The specialists stay listed after their grants so lost materials can be fetched again.
local function newSpecialists()
    return
    {
        bahamut.enpcClass.GERULF,
        bahamut.enpcClass.RSUSHMO,
        bahamut.enpcClass.FRAILOISE,
        { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Cul306_Bethel_Trigger' },
        { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Cul306_Ramp_Trigger' },
    }
end

quest.phases =
{
    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.PRUDENTIA,         icon = bahamut.questIcon.MAP,  when = isEchoPending },
            { enpc = bahamut.enpcClass.CHARLYS,           icon = bahamut.questIcon.MAP,  when = isLeadPending },
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,        push = isLeadDone, uniqueId = 'Cul306_64_Trigger' },
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,        push = isLeadDone, uniqueId = 'Cul306_Bethel_Trigger' },
        },

        markers =
        {
            { marker = bahamut.journalMarker.somethingInTheSoup.PRUDENTIA,  when = isEchoPending },
            { marker = bahamut.journalMarker.somethingInTheSoup.CHARLYS,    when = isLeadPending },
            { marker = bahamut.journalMarker.somethingInTheSoup.OBJECTIVE2, when = isStatuePending },
            { marker = bahamut.journalMarker.somethingInTheSoup.PRUDENTIA2, when = isStatueReached },
        },
    },

    [10] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.GERULF,            icon = bahamut.questIcon.MAP,  when = isMeatPending },
            { enpc = bahamut.enpcClass.RSUSHMO,           icon = bahamut.questIcon.MAP,  when = isSpicePending },
            { enpc = bahamut.enpcClass.FRAILOISE,         icon = bahamut.questIcon.MAP,  when = isRecipePending },
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,          push = true, uniqueId = 'Cul306_Bethel_Trigger' },
        },

        markers =
        {
            { marker = bahamut.journalMarker.somethingInTheSoup.GERULF,    when = isMeatPending },
            { marker = bahamut.journalMarker.somethingInTheSoup.RSUSHMO,   when = isSpicePending },
            { marker = bahamut.journalMarker.somethingInTheSoup.FRAILOISE, when = isRecipePending },
        },
    },

    [15] =
    {
        enpcs = newSpecialists(),
        markers = { bahamut.journalMarker.somethingInTheSoup.OBJECTIVE5 },
    },

    [20] =
    {
        enpcs = newSpecialists(),
        markers = { bahamut.journalMarker.somethingInTheSoup.OBJECTIVE5 },
    },

    [25] =
    {
        enpcs = newSpecialists(),
        markers = { bahamut.journalMarker.somethingInTheSoup.OBJECTIVE4 },
    },

    [30] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.CHARLYS,           icon = bahamut.questIcon.PLATE, when = isChased },
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE,  talk = false,   push = isChasePending, uniqueId = 'Cul306_64_Trigger' },
        },

        markers =
        {
            { marker = bahamut.journalMarker.somethingInTheSoup.OBJECTIVE2, when = isChasePending },
            { marker = bahamut.journalMarker.somethingInTheSoup.CHARLYS,    when = isChased },
        },
    },
}

-- The journal lists the live counts, never a stored copy.
quest.getJournalInformation = function(player, activeQuest)
    local prog = quest:getProg(player)
    if prog == 5 then
        local done = 0
        for _, flag in ipairs({ 'Echoed', 'Led', 'AtStatue' }) do
            done = done + (quest:getFlag(activeQuest, flag) and 1 or 0)
        end

        return done, 0, 0, 0, 3
    elseif prog == 10 then
        return countGrants(activeQuest), 0, 0, 0, 3
    elseif prog == 15 then
        return (isFoulbellyCooked(player, activeQuest) or isDevilbellyCooked(player, activeQuest)) and 1 or 0, 0, 0, 0, 1
    elseif prog == 20 or prog == 25 then
        return isDevilbellyCooked(player, activeQuest) and 1 or 0, 0, 0, 0, 1
    elseif prog == 30 then
        return isChased(player, nil, activeQuest) and 1 or 0, 0, 0, 0, 1
    end

    return 0, 0, 0, 0, 0
end

-- A scene-less beat has no finished event to record, so it names its own cause.
local function advanceNow(player, milestone, phase)
    local result = quest:transition(player,
        {
            milestone = milestone,
            prog = { from = quest:getProg(player), to = phase },
            journal = { phase = phase },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        quest:updateENpcs(player)
    end
end

-- Lost materials are made good only while no meatball cooked this run is held.
local function topUpMaterials(player, activeQuest)
    if isFoulbellyCooked(player, activeQuest) or isDevilbellyCooked(player, activeQuest) then
        return
    end

    if quest:getFlag(activeQuest, 'MeatGiven') and bahamut.questItems.countNqAndHq(player, bahamut.item.QUEER_SMELLING_MEAT) == 0 then
        grantItem(player, bahamut.item.QUEER_SMELLING_MEAT, 1)
    end

    if quest:getFlag(activeQuest, 'SpiceGiven') and bahamut.questItems.countNqAndHq(player, bahamut.item.SWEET_SMELLING_SPICE) == 0 then
        grantItem(player, bahamut.item.SWEET_SMELLING_SPICE, 1)
    end
end

local function missingDevilshrooms(player)
    return DEVILSHROOMS_NEEDED - bahamut.questItems.countNqAndHq(player, bahamut.item.DEVILSHROOM)
end

-- The grant never exceeds two and stops once the Devilbelly is made.
local function topUpDevilshrooms(player, activeQuest)
    if isDevilbellyCooked(player, activeQuest) then
        return
    end

    local missing = missingDevilshrooms(player)
    if missing > 0 then
        grantItem(player, bahamut.item.DEVILSHROOM, missing)
    end
end

-- Only a yes to the Echo ask counts.
local function echoOnFinish(player, npc, activeQuest, eventName, cause, result)
    if result == 1 then
        quest:setFlag(activeQuest, 'Echoed', true)
        quest:updateENpcs(player)
    end
end

local function leadOnTrigger(player, npc, activeQuest)
    quest:setFlag(activeQuest, 'Led', true)
    quest:updateENpcs(player)
    player:endEvent()
end

local function statueOnPush(player, npc, activeQuest)
    quest:setFlag(activeQuest, 'AtStatue', true)
    quest:updateENpcs(player)
    player:endEvent()
end

local bethelAdvance = quest:advanceOnFinish('bethel:witnessed', 10)

-- A full bag keeps the step, so the scene plays again on a later push.
local function bethelOnFinish(player, npc, activeQuest, eventName, cause, result)
    if result == 1 then
        local missing = missingDevilshrooms(player)
        local reward = { items = { { itemId = bahamut.item.DEVILSHROOM, quantity = missing } } }
        if missing > 0 and bahamut.questReward.check(player, reward) ~= bahamut.invError.SUCCESS then
            return
        end

        topUpDevilshrooms(player, activeQuest)
        bethelAdvance(player, npc, activeQuest)
    end
end

local function bethelTopUpOnPush(player, npc, activeQuest)
    topUpDevilshrooms(player, activeQuest)
    player:endEvent()
end

local function advanceAfterGrants(player, activeQuest)
    if countGrants(activeQuest) >= 3 then
        advanceNow(player, 'materials:gathered', 15)
    end
end

-- The cook check runs on every specialist talk, after the missing materials are made good.
local function checkCooking(player, activeQuest)
    local prog = quest:getProg(player)
    -- Cooking the Devilbelly uses the Foulbelly up, so either one proves phase 15 done.
    if prog == 15 and (isFoulbellyCooked(player, activeQuest) or isDevilbellyCooked(player, activeQuest)) then
        advanceNow(player, 'foulbelly:cooked', 20)
        prog = 20
    end

    if prog == 20 and isDevilbellyCooked(player, activeQuest) then
        advanceNow(player, 'devilbelly:cooked', 25)
    end

    topUpMaterials(player, activeQuest)
end

local function newSpecialistOnTrigger(eventName, flag)
    return function(player, npc, activeQuest)
        if quest:getProg(player) == 10 and not quest:getFlag(activeQuest, flag) then
            if eventName ~= nil then
                return quest:progressEvent(eventName)
            end

            -- Frailoise has no recovered recipe scene, so the recipe is learned silently.
            quest:setFlag(activeQuest, flag, true)
            advanceAfterGrants(player, activeQuest)
            quest:updateENpcs(player)
        else
            checkCooking(player, activeQuest)
        end

        player:endEvent()
        return nil
    end
end

-- A full bag keeps the flag clear, so the specialist hands the material over on
-- a later talk. The top-ups skip this check because they replace lost materials.
local function newGrantOnFinish(itemId, flag)
    local reward = { items = { { itemId = itemId } } }
    return function(player, npc, activeQuest)
        if quest:getFlag(activeQuest, flag) then
            return
        end

        if bahamut.questReward.check(player, reward) ~= bahamut.invError.SUCCESS then
            return
        end

        grantItem(player, itemId, 1)
        quest:setFlag(activeQuest, flag, true)
        advanceAfterGrants(player, activeQuest)
        quest:updateENpcs(player)
    end
end

local function rampOnPush(player, npc, activeQuest)
    if isDevilbellyCooked(player, activeQuest) then
        return quest:progressEvent('processEvent060')
    end

    player:endEvent()
    return nil
end

local rampAdvance = quest:advanceOnFinish('meatball:delivered', 30)

local function rampOnFinish(player, npc, activeQuest)
    if isDevilbellyCooked(player, activeQuest) then
        bahamut.questItems.removeNqOrHq(player, bahamut.item.DEVILBELLY_MEATBALL)
        rampAdvance(player, npc, activeQuest)
    end
end

local function chaseOnFinish(player, npc, activeQuest)
    quest:setFlag(activeQuest, 'Chased', true)
    quest:updateENpcs(player)
end

local completeForCharlys = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 30 },
        journal = { phase = 30 },
        complete = true,
    })

-- The reward answers only while the player is again a Culinarian of the offer
-- level; a class change pauses the quest instead of paying the new active class.
local function charlysFinaleOnFinish(player, npc, activeQuest)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    local progFrom = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not quest:meetsLevelRequirement(player) then
        return
    end

    completeForCharlys(player, npc, activeQuest)
end

local function acceptFromPrudentia(player, npc)
    return quest:sequence(
        quest:event('processEventPrudentiaStart'):actor(getStaticActor('Cul306')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.class.culinarian.SOMETHING_IN_THE_SOUP) == false then
                return true
            end

            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            -- The challenge opens at once, so the meatballs held now are the baselines.
            quest:advance('challenge:opened', { from = 0, to = 5 },
                {
                    [quest.counters.foulbellyBaseline] = bahamut.questItems.countNqAndHq(acceptingPlayer, bahamut.item.FOULBELLY_MEATBALL),
                    [quest.counters.devilbellyBaseline] = bahamut.questItems.countNqAndHq(acceptingPlayer, bahamut.item.DEVILBELLY_MEATBALL),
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
            ['Prudentia'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromPrudentia,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog, activeQuest)
            return prog == 5 and isEchoPending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Prudentia'] = quest:progressEvent('processEvent020'),

            onFinish =
            {
                ['processEvent020'] = echoOnFinish,
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 5 and isLeadPending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Charlys'] = { onTrigger = leadOnTrigger },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 5 and isStatuePending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Cul306_64_Trigger'] = { onPush = statueOnPush },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 5 and isStatueReached(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Cul306_Bethel_Trigger'] = { onPush = quest:progressEvent('processEvent050') },

            onFinish =
            {
                ['processEvent050'] = bethelOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog >= 10 and prog <= 25
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Gerulf'] = { onTrigger = newSpecialistOnTrigger('processEvent030', 'MeatGiven') },
            ['Rsushmo'] = { onTrigger = newSpecialistOnTrigger('processEvent040', 'SpiceGiven') },
            ['Frailoise'] = { onTrigger = newSpecialistOnTrigger(nil, 'RecipeLearned') },
            ['Cul306_Bethel_Trigger'] = { onPush = bethelTopUpOnPush },

            onFinish =
            {
                ['processEvent030'] = newGrantOnFinish(bahamut.item.QUEER_SMELLING_MEAT, 'MeatGiven'),
                ['processEvent040'] = newGrantOnFinish(bahamut.item.SWEET_SMELLING_SPICE, 'SpiceGiven'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 25
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Cul306_Ramp_Trigger'] = { onPush = rampOnPush },

            onFinish =
            {
                ['processEvent060'] = rampOnFinish,
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 30 and isChasePending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Cul306_64_Trigger'] = { onPush = quest:progressEvent('processEvent065') },

            onFinish =
            {
                ['processEvent065'] = chaseOnFinish,
            },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 30 and isChased(player, prog, activeQuest) and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Charlys'] = quest:progressEvent('processEvent070'),

            onFinish =
            {
                ['processEvent070'] = charlysFinaleOnFinish,
            },
        },
    },
}

return quest
