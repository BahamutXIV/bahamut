-----------------------------------
-- Quest: Proceed with Caution
-- Quest ID: 110654
-- Quest Actor: Etc1g0
-- Wiki: https://bahamut.miraheze.org/wiki/Proceed_with_Caution
-- Seq 0: fuel the three Watchers with Sandre's ceruleum compound
-- Seq 1: return to Sandre at the Greatloam Growery
-- Seq 2: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.side.PROCEED_WITH_CAUTION)

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-client-data:manifests/tables.json quest_new_reward.csv row 110654: item 8080617 x1 and 300 EXP.
    ['completion:event'] =
    {
        exp = 300,
        items = { { itemId = bahamut.item.DODOSKIN_SHOES } },
        consume = { { itemId = bahamut.item.CERULEUM_COMPOUND, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

local watcherMilestones = { 'watcher:first', 'watcher:second', 'watcher:third' }

local function isFirstWatcherMarked(player)
    return quest:getCharVar(player, 'Milestone:watcher:first') == 0
end

local function isSecondWatcherMarked(player)
    return quest:getCharVar(player, 'Milestone:watcher:second') == 0
end

local function isThirdWatcherMarked(player)
    return quest:getCharVar(player, 'Milestone:watcher:third') == 0
end

-- Objective coordinates: xivl-client-data:manifests/tables.json quest_marker.csv rows 11065401..11065404.
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            bahamut.enpcClass.SANDRE,
            {
                enpc = bahamut.enpcClass.PROCEED_WITH_CAUTION_WATCHER_1,
                icon = bahamut.questIcon.MAP,
                talk = isFirstWatcherMarked,
                when = isFirstWatcherMarked,
                uniqueId = 'Etc1g0_Watcher_1',
            },
            {
                enpc = bahamut.enpcClass.PROCEED_WITH_CAUTION_WATCHER_2,
                icon = bahamut.questIcon.MAP,
                talk = isSecondWatcherMarked,
                when = isSecondWatcherMarked,
                uniqueId = 'Etc1g0_Watcher_2',
            },
            {
                enpc = bahamut.enpcClass.PROCEED_WITH_CAUTION_WATCHER_3,
                icon = bahamut.questIcon.MAP,
                talk = isThirdWatcherMarked,
                when = isThirdWatcherMarked,
                uniqueId = 'Etc1g0_Watcher_3',
            },
        },
        markers =
        {
            { marker = bahamut.journalMarker.proceedWithCaution.WATCHER_1, when = isFirstWatcherMarked },
            { marker = bahamut.journalMarker.proceedWithCaution.WATCHER_2, when = isSecondWatcherMarked },
            { marker = bahamut.journalMarker.proceedWithCaution.WATCHER_3, when = isThirdWatcherMarked },
        },
    },
    [1] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SANDRE, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.proceedWithCaution.SANDRE },
    },
    [2] = {},
}

quest.onAbandonQuest = function(player)
    player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.CERULEUM_COMPOUND, 1)
end

-- xivl-client-data:manifests/tables.json xtx_journalxtxFst.csv rows 213/214 use the item state and objective total.
quest.getJournalInformation = function(player)
    return bahamut.questItems.has(player, bahamut.item.CERULEUM_COMPOUND) and 1 or 0, 0, 0, 0, 3
end

-- xivl-client-scripts:lua/scripts/quest/scenario/etc/etc1g0.calls.json, processEventSandreStart:
-- the argument supplies the objective total, and result 1 accepts the quest.
local function sandreStartOnTrigger(player, npc)
    local answer = callClientFunction(player, 'delegateEvent', player, getStaticActor('Etc1g0'), 'processEventSandreStart', 3)
    player:endEvent()
    if answer ~= 1 or not quest.canAcceptQuest(player) then
        return
    end

    -- addQuest returns nothing, so acceptance is read back before the item grant.
    player:addQuest(quest.questId)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest ~= nil then
        bahamut.questItems.giveKeyItem(player, bahamut.item.CERULEUM_COMPOUND)
        bahamut.quest.refreshENpcs(activeQuest)
    end
end

local function sandreReminderOnTrigger(player, npc, activeQuest)
    bahamut.questItems.giveKeyItem(player, bahamut.item.CERULEUM_COMPOUND)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent000')
    player:endEvent()
end

local function newWatcherOnTrigger(milestone)
    return function(player, npc, activeQuest)
        if not bahamut.quest.isSameRun(quest, player, activeQuest, 0) or
            quest:getCharVar(player, 'Milestone:' .. milestone) ~= 0 or
            not bahamut.questItems.has(player, bahamut.item.CERULEUM_COMPOUND) then
            player:endEvent()
            return
        end

        local fueled = 1
        for _, prior in ipairs(watcherMilestones) do
            if quest:getCharVar(player, 'Milestone:' .. prior) ~= 0 then
                fueled = fueled + 1
            end
        end

        -- One transition persists the actor receipt, counter and final journal phase together.
        local result = quest:transition(player,
            {
                milestone = milestone,
                prog = { from = 0, to = fueled == 3 and 1 or 0 },
                journal = { phase = fueled == 3 and 1 or 0, counters = { [0] = fueled } },
                cause = 'coroutineComplete',
            }, activeQuest)
        if result == 'applied' then
            if fueled == 3 then
                attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
            end

            bahamut.quest.refreshENpcs(activeQuest)
        end

        player:endEvent()
    end
end

local function sandreClearOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.CERULEUM_COMPOUND) then
        bahamut.questItems.giveKeyItem(player, bahamut.item.CERULEUM_COMPOUND)
    end

    if bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    -- xivl-client-scripts:lua/scripts/quest/scenario/etc/etc1g0.calls.json, processEvent010:
    -- the argument selects the botanist line in etc1g0.csv row 15.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent010',
        player:getClass() == bahamut.classId.BTN and 1 or 0)
    if bahamut.quest.isSameRun(quest, player, activeQuest, 1) then
        quest:transition(player,
            {
                milestone = 'completion:event',
                prog = { from = 1, to = 2 },
                journal = { phase = 2 },
                cause = 'coroutineComplete',
                complete = true,
            }, activeQuest)
    end

    player:endEvent()
end

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Sandre'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = sandreStartOnTrigger },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog) return prog == 0 end,
        [bahamut.zone.GRIDANIA_206] = { ['Sandre'] = { onTrigger = sandreReminderOnTrigger } },
        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Etc1g0_Watcher_1'] = { onTrigger = newWatcherOnTrigger('watcher:first') },
            ['Etc1g0_Watcher_2'] = { onTrigger = newWatcherOnTrigger('watcher:second') },
            ['Etc1g0_Watcher_3'] = { onTrigger = newWatcherOnTrigger('watcher:third') },
        },
    },
    {
        check = function(player, prog) return prog == 1 end,
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Sandre'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = sandreClearOnTrigger },
        },
    },
}

return quest
