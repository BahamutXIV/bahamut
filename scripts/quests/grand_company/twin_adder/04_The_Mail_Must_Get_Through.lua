-----------------------------------
-- Quest: The Mail Must Get Through
-- Quest ID: 111604
-- Quest Actor: Com0g4
-- Wiki: https://bahamut.miraheze.org/wiki/The_Mail_Must_Get_Through
-- Seq 0: accept Fulke's orders
-- Seq 10: enter the field duty at the North Shroud post and defeat three imperial waves
-- Seq 20: report the imperial letter to Fulke, who keeps it with the player
-- Seq 30: exchange the letter with Radulf for the magitek designs
-- Seq 40: return the magitek designs to Fulke
-- Seq 50: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH, 'Quest/SimpleQuestBattle/QuestDirectorCom0g401')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (111604).
    -- xivl-client-data:docs/grand-company-reward-rows.md (quest_new_reward row 111604).
    -- The log awards 'You are awarded 500 Serpent Seals.' (yryB7DxHg48 9:08).
    ['completion:event'] =
    {
        exp = 1541,
        seal_company = bahamut.grandCompany.TWIN_ADDER,
        seal_amount = 500,
        consume = { { itemId = bahamut.item.MAGITEK_DESIGNS, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.ADDERS_NEST_EGG) and
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.TWIN_ADDER)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 50
end

quest.contentAreas =
{
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0g401',
        content = 'SimpleContentCom0g401',
        contentZoneId = bahamut.zone.NORTH_SHROUD,
        from = 'currentArea',
        -- The journal says 'Up to two party members may accompany you.'
        -- (xivl-client-data:manifests/tables.json xtx_journalxtxFst.csv row 278, gLFUoKLFnHw 0:48).
        maxPartySize = 3,
    },
}

-- Journal phase 0 shows xtx_journalxtxFst row 278 at Prog 10 (gLFUoKLFnHw 1:48).
-- Calibration, not retail: phases 1..3 for Prog 20..40 follow Arms Race's 0-based branch scheme.
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            -- The push circle is the class's shared radius 6 (calibration, not retail).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0g4_Battle_Entry' },
            bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
        },
        markers = { bahamut.journalMarker.theMailMustGetThrough.BATTLE_ENTRY },
    },
    [1] =
    {
        -- Retail shows Fulke's talk '!' after the duty (yryB7DxHg48 3:40, gLFUoKLFnHw 6:54).
        enpcs = { { enpc = bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.theMailMustGetThrough.FULKE },
    },
    [2] =
    {
        -- Retail shows Radulf's talk '!' (yryB7DxHg48 5:42).
        enpcs =
        {
            { enpc = bahamut.enpcClass.RADULF, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
        },
        markers = { bahamut.journalMarker.theMailMustGetThrough.RADULF },
    },
    [3] =
    {
        enpcs =
        {
            -- Retail draws a blue orb '!' on Fulke here (yryB7DxHg48 8:15).
            { enpc = bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, icon = bahamut.questIcon.PLATE },
            -- Radulf stays talkable to replace lost designs.
            bahamut.enpcClass.RADULF,
        },
        markers = { bahamut.journalMarker.theMailMustGetThrough.FULKE },
    },
    [4] = {},
}

quest.onEventStarted = quest:eventStartedAtProg(10)

-- Quest item rows: xivl-client-data:docs/grand-company-dialogue-variants.md
-- (Journal item parameter branches). INFERRED: each value is 1 while the item is held.
quest.getJournalInformation = function(player)
    return bahamut.questItems.has(player, bahamut.item.IMPERIAL_LETTER) and 1 or 0,
        bahamut.questItems.has(player, bahamut.item.MAGITEK_DESIGNS) and 1 or 0
end

-- Event names and accept answer: xivl-client-scripts:lua/registry.json (Com0g4),
-- xivl-client-scripts:docs/job-grand-company-event-contracts.md (Com0g4 Start).
local function fulkeStartOnTrigger(player, npc, activeQuest)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest or getStaticActor('Com0g4'), 'processEventStart')
    player:endEvent()
    if answer ~= 1 then
        return true
    end

    if activeQuest == nil then
        if not quest.canAcceptQuest(player) then
            return true
        end

        player:addQuest(quest.questId)
        activeQuest = player:getQuest(quest.questId)
    end

    quest:advanceOwned(player, activeQuest, 0, 10, 0, 'orders:accepted')
    return true
end

-- Calibration, not retail: the retail refusal text is unidentified.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

-- Retail runs the duty in the open field with no load; the private content area is a server choice.
local function fieldOnPush(player, npc, activeQuest)
    local pos = player:getPos()
    if player:isDead() or player:getPrivateArea() ~= nil or
        (pos[0] - bahamut.companyFieldPosts.mailMustGetThrough.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.mailMustGetThrough.z) ^ 2 > 14 ^ 2 then
        player:endEvent()
        return
    end

    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'field')
    if entrants == nil then
        player:sendMessage(bahamut.messageType.SYSTEM, '',
            entrantRefusals[refusal] or entrantRefusals.memberNotReady)
        player:endEvent()
        return
    end

    -- Retail asks 'Duty calls. Do you wish to proceed with ...' (worldMaster row 25015;
    -- gLFUoKLFnHw 4:03, yryB7DxHg48 1:58).
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    quest:enterContent(player, 'field', bahamut.companyFieldPosts.mailMustGetThrough, entrants)
end

local function fulkeReportOnTrigger(player, npc, activeQuest)
    -- Prog 20 is the victory receipt, so delivery can retry without another fight.
    -- Retail keeps the letter through the report (J3uHi7NtJ8c 0:20).
    if not bahamut.questItems.giveKeyItem(player, bahamut.item.IMPERIAL_LETTER) then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventFulke')
    player:endEvent()
    quest:advanceOwned(player, activeQuest, 20, 30, 2, 'letter:reported')
end

local function radulfOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.IMPERIAL_LETTER) and
        not bahamut.questItems.has(player, bahamut.item.MAGITEK_DESIGNS) then
        -- The completed battle still proves the letter if it was lost in transit.
        if not bahamut.questItems.giveKeyItem(player, bahamut.item.IMPERIAL_LETTER) then
            player:endEvent()
            return
        end
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventRadulf')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) or
        not bahamut.questItems.giveKeyItem(player, bahamut.item.MAGITEK_DESIGNS) then
        return
    end

    if quest:advanceOwned(player, activeQuest, 30, 40, 3, 'designs:received') then
        -- Retail removes the letter silently (J3uHi7NtJ8c 6:07).
        -- Saving the exchange first leaves a recoverable receipt across a disconnect.
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.IMPERIAL_LETTER, 1)
    end
end

local function radulfReminderOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventRadulfFree')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, 40) then
        bahamut.questItems.giveKeyItem(player, bahamut.item.MAGITEK_DESIGNS)
    end
end

local function fulkeClearOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.MAGITEK_DESIGNS) then
        player:endEvent()
        return
    end

    -- A paid milestone only retries completion. Otherwise refuse before Clear
    -- shows a seal total the wallet cannot take.
    if quest:getCharVar(player, 'Milestone:completion:event') == 0 and
        bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    -- A saved exchange may outlive the separate removal of the letter.
    if bahamut.questItems.has(player, bahamut.item.IMPERIAL_LETTER) then
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.IMPERIAL_LETTER, 1)
    end

    -- Arguments 0, 0 select the com0g410 cutscene; any other pair selects dialogue
    -- (xivl-client-scripts:docs/quest-event-client-contracts.md, Com0g4.processEventClear).
    -- Era videos show the dialogue branch at turn-in (yryB7DxHg48 8:23-9:08), and what the
    -- arguments mean server-side is unresolved.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventClear', 0, 0)
    if bahamut.quest.isSameRun(quest, player, activeQuest, 40) then
        local result = quest:transition(player,
            {
                milestone = 'completion:event',
                prog = { from = 40, to = 50 },
                journal = { phase = 4 },
                cause = 'coroutineComplete',
                complete = true,
            }, activeQuest)
        -- A settled talk clears the report mark; a failed settlement keeps the quest and its mark.
        if result == 'queued' or result == 'applied' or result == 'alreadyApplied' then
            npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end

    player:endEvent()
end

-- Retail arbitration between Fulke's offers is unknown. The orders outrank It Kills
-- with Fire's default-tier offer, so the two offers never tie.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,
        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = fulkeStartOnTrigger },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,
        [bahamut.zone.ADDERS_NEST] = { ['Serpent_Fulke'] = { onTrigger = fulkeStartOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 10
        end,
        [bahamut.zone.ADDERS_NEST] = { ['Serpent_Fulke'] = quest:progressEvent('processEventStartAfter') },
        [bahamut.zone.NORTH_SHROUD] = { ['Com0g4_Battle_Entry'] = { onPush = fieldOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 20
        end,
        [bahamut.zone.ADDERS_NEST] = { ['Serpent_Fulke'] = { onTrigger = fulkeReportOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 30
        end,
        [bahamut.zone.ADDERS_NEST] = { ['Serpent_Fulke'] = quest:progressEvent('processEventFulkeFree') },
        [bahamut.zone.EASTERN_THANALAN] = { ['Radulf'] = { onTrigger = radulfOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 40
        end,
        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = fulkeClearOnTrigger },
        },
        [bahamut.zone.EASTERN_THANALAN] = { ['Radulf'] = { onTrigger = radulfReminderOnTrigger } },
    },
}

return quest
