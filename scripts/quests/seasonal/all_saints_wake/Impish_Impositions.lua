-----------------------------------
-- Quest: Impish Impositions
-- Quest ID: 110800
-- Quest Actor: Spl0i2
-- Wiki: https://bahamut.miraheze.org/wiki/Impish_Impositions
-- Seq 0: Seek disguised imps in the three cities and collect treats.
-----------------------------------

local quest = Quest:new(bahamut.quest.seasonal.allSaintsWake.IMPISH_IMPOSITIONS)

quest.canAcceptQuest = function(player)
    return player:getAllSaintsWakeState().active and not player:hasCompletedQuest(quest.questId)
end

quest.canCompleteQuest = function(player)
    -- Completion belongs to the atomic native prize transaction.
    return false
end

local event = require('events/all_saints_wake')

local function isInLimsaLominsa(player)
    local zone = player:getZoneId()
    return player:getAllSaintsWakeState().active and
        (zone == bahamut.zone.LIMSA_LOMINSA or zone == bahamut.zone.LIMSA_LOMINSA_230)
end

local function isInGridania(player)
    local zone = player:getZoneId()
    return player:getAllSaintsWakeState().active and
        (zone == bahamut.zone.GRIDANIA or zone == bahamut.zone.GRIDANIA_206)
end

local function isInUldah(player)
    local zone = player:getZoneId()
    return player:getAllSaintsWakeState().active and
        (zone == bahamut.zone.ULDAH or zone == bahamut.zone.ULDAH_209)
end

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.URSIELLE,                      when = isInLimsaLominsa },
            { enpc = bahamut.enpcClass.MUDEDE,                        when = isInGridania },
            { enpc = bahamut.enpcClass.YVANE,                         when = isInUldah },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_LIMSA_1,    when = isInLimsaLominsa },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_LIMSA_2,    when = isInLimsaLominsa },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_LIMSA_3,    when = isInLimsaLominsa },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_GRIDANIA_1, when = isInGridania },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_GRIDANIA_2, when = isInGridania },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_GRIDANIA_3, when = isInGridania },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_ULDAH_1,    when = isInUldah },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_ULDAH_2,    when = isInUldah },
            { enpc = bahamut.enpcClass.HALLOWEEN_DISGUISE_ULDAH_3,    when = isInUldah },
        },
        markers =
        {
            { marker = bahamut.journalMarker.impishImpositions.URSIELLE,          when = isInLimsaLominsa },
            { marker = bahamut.journalMarker.impishImpositions.MUDEDE,            when = isInGridania },
            { marker = bahamut.journalMarker.impishImpositions.YVANE,             when = isInUldah },
            { marker = bahamut.journalMarker.impishImpositions.LIMSA_SEARCH_1,    when = isInLimsaLominsa },
            { marker = bahamut.journalMarker.impishImpositions.LIMSA_SEARCH_2,    when = isInLimsaLominsa },
            { marker = bahamut.journalMarker.impishImpositions.LIMSA_SEARCH_3,    when = isInLimsaLominsa },
            { marker = bahamut.journalMarker.impishImpositions.GRIDANIA_SEARCH_1, when = isInGridania },
            { marker = bahamut.journalMarker.impishImpositions.GRIDANIA_SEARCH_2, when = isInGridania },
            { marker = bahamut.journalMarker.impishImpositions.ULDAH_SEARCH_1,    when = isInUldah },
            { marker = bahamut.journalMarker.impishImpositions.ULDAH_SEARCH_2,    when = isInUldah },
            { marker = bahamut.journalMarker.impishImpositions.ULDAH_SEARCH_3,    when = isInUldah },
        },
    },
}

local updateHuntEnpcs = quest.onStateChange
quest.onStateChange = function(player, activeQuest)
    if player:getAllSaintsWakeState().active then
        updateHuntEnpcs(player, activeQuest)
    end
end

quest.getJournalInformation = function(player, activeQuest)
    return 0, 0, 0, 0, 0
end

local function offerQuest(player, npc, startEvent)
    local claimStatus = player:allSaintsWake(npc, 'inspect')
    if not claimStatus.applied then
        return
    end

    -- Only showQuestInfomation result 1 accepts: xivl-client-scripts:docs/impish-impositions-client-contract.md.
    local accepted = callClientFunction(player, 'delegateEvent', player, getStaticActor('Spl0i2'), startEvent, 0)
    if accepted == 1 and player:allSaintsWake(npc, 'inspect', claimStatus).applied and
        not player:hasQuest(quest.questId) and quest.canAcceptQuest(player) then
        if player:addQuest(quest.questId) == false then
            return
        end

        quest:transition(player,
            {
                milestone = 'hunt:start',
                prog = { from = 0, to = 0 },
                journal = { phase = 0 },
                cause = 'coroutineComplete',
            })
    end
end

local function runnerOnTrigger(player, npc)
    local claimStatus = player:allSaintsWake(npc, 'inspect')
    if not claimStatus.applied then
        return
    end

    local variant = isInLimsaLominsa(player) and 0 or isInGridania(player) and 1 or 2
    -- Spl0i2 owns the four-prize selector and confirmation.
    local selected = callClientFunction(player, 'delegateEvent', player, getStaticActor('Spl0i2'),
        'processEventSUMFES001', 0, variant)
    if player:allSaintsWake(npc, 'inspect', claimStatus).applied then
        player:allSaintsWake(npc, 'exchangePrize', claimStatus, selected)
    end
end

local function basketOnTrigger(player, npc)
    local claimStatus = player:allSaintsWake(npc, 'inspect')
    if claimStatus.applied then
        player:allSaintsWake(npc, 'searchBasket', claimStatus)
    end
end

local function impOnTrigger(player, npc)
    local claimStatus = player:allSaintsWake(npc, 'inspect')
    if not claimStatus.applied then
        return
    end

    local riddle = player:allSaintsWake(npc, 'claimImp', claimStatus)
    if not riddle.applied then
        return
    end

    claimStatus = riddle
    callClientFunction(player, 'firstUboa', player)
    if not player:allSaintsWake(npc, 'inspect', claimStatus).applied then
        return
    end

    callClientFunction(player, 'firstTalkNomalEvent', riddle.question)
    if not player:allSaintsWake(npc, 'inspect', claimStatus).applied then
        return
    end

    -- expectedChoice is the server-selected one-based position.
    -- xivl-client-scripts:docs/impish-impositions-client-contract.md, Imp question arguments and answer returns.
    local outcome = callClientFunction(player, 'firstTalkAskEvent', player, riddle.question,
        riddle.choice1, riddle.choice2, riddle.choice3, riddle.expectedChoice)
    if (outcome == 0 or outcome == 1) and
        player:allSaintsWake(npc, 'inspect', claimStatus).applied then
        local settled = player:allSaintsWake(npc, 'answerImp', claimStatus, outcome)
        -- The native settlement refuses atomically; only the explanation is published here.
        if settled.refusal == 'inventoryFull' then
            callClientFunction(player, 'itemFullEvent', player)
            player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.INVENTORY_FULL,
                bahamut.messageType.SYSTEM)
        end
    end

    player:allSaintsWake(npc, 'releaseImp', claimStatus)
end

bahamut.questDispatch.registerTopic(
    {
        actorClassId = event.basketClassId,
        staticActor = 'Spl0i2',
        -- Active and completed participants share each basket once.
        check = function(player)
            return player:getAllSaintsWakeState().active and
                (player:hasQuest(quest.questId) or player:hasCompletedQuest(quest.questId))
        end,
        onTrigger = basketOnTrigger,
    })

-- Completed participants retain runner and nighttime hunting access.
for _, classId in ipairs(
    {
        bahamut.enpcClass.URSIELLE, bahamut.enpcClass.MUDEDE, bahamut.enpcClass.YVANE,
        bahamut.enpcClass.HALLOWEEN_DISGUISE_LIMSA_1, bahamut.enpcClass.HALLOWEEN_DISGUISE_LIMSA_2,
        bahamut.enpcClass.HALLOWEEN_DISGUISE_LIMSA_3, bahamut.enpcClass.HALLOWEEN_DISGUISE_GRIDANIA_1,
        bahamut.enpcClass.HALLOWEEN_DISGUISE_GRIDANIA_2, bahamut.enpcClass.HALLOWEEN_DISGUISE_GRIDANIA_3,
        bahamut.enpcClass.HALLOWEEN_DISGUISE_ULDAH_1, bahamut.enpcClass.HALLOWEEN_DISGUISE_ULDAH_2,
        bahamut.enpcClass.HALLOWEEN_DISGUISE_ULDAH_3,
    }) do
    bahamut.questDispatch.registerTopic(
        {
            actorClassId = classId,
            staticActor = 'Spl0i2',
            check = function(player)
                return player:getAllSaintsWakeState().active and player:hasCompletedQuest(quest.questId)
            end,
            onTrigger = (classId == bahamut.enpcClass.URSIELLE or classId == bahamut.enpcClass.MUDEDE or
                classId == bahamut.enpcClass.YVANE) and runnerOnTrigger or impOnTrigger,
        })
end

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            Ursielle = { onTrigger = function(player, npc) offerQuest(player, npc, 'processEventHWLStart') end },
        },
        [bahamut.zone.GRIDANIA_206] =
        {
            Mudede = { onTrigger = function(player, npc) offerQuest(player, npc, 'processEventHWGStart') end },
        },
        [bahamut.zone.ULDAH] =
        {
            Yvane = { onTrigger = function(player, npc) offerQuest(player, npc, 'processEventHWUStart') end },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return player:getAllSaintsWakeState().active and prog == 0
        end,
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            Ursielle = { onTrigger = runnerOnTrigger },
            Halloween_Imp_0_1 = { onTrigger = impOnTrigger },
            Halloween_Imp_0_2 = { onTrigger = impOnTrigger },
            Halloween_Imp_0_3 = { onTrigger = impOnTrigger },
        },
        [bahamut.zone.GRIDANIA_206] =
        {
            Mudede = { onTrigger = runnerOnTrigger },
            Halloween_Imp_1_1 = { onTrigger = impOnTrigger },
            Halloween_Imp_1_2 = { onTrigger = impOnTrigger },
            Halloween_Imp_1_3 = { onTrigger = impOnTrigger },
        },
        [bahamut.zone.ULDAH] =
        {
            Yvane = { onTrigger = runnerOnTrigger },
        },
        [bahamut.zone.ULDAH_209] =
        {
            Halloween_Imp_2_1 = { onTrigger = impOnTrigger },
            Halloween_Imp_2_2 = { onTrigger = impOnTrigger },
            Halloween_Imp_2_3 = { onTrigger = impOnTrigger },
        },
    },
}

return quest
