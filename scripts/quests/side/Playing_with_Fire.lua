-----------------------------------
-- Quest: Playing with Fire
-- Quest ID: 110655
-- Quest Actor: Etc1g1
-- Wiki: https://bahamut.miraheze.org/wiki/Playing_with_Fire
-- Seq 0: release the elemental at the three extinguished hearths
-- Seq 1: return the heated gallipot to Maroile at Stillglade Fane
-- Seq 2: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.side.PLAYING_WITH_FIRE)

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-client-data:manifests/tables.json quest_new_reward.csv row 110655: item 8090402 x1 and 500 EXP.
    ['completion:event'] =
    {
        exp = 500,
        items = { { itemId = bahamut.item.ROPE_BELT } },
        consume = { { itemId = bahamut.item.HEATED_GALLIPOT, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

local hearthMilestones = { 'hearth:first', 'hearth:second', 'hearth:third' }

local function isFirstHearthMarked(player)
    return quest:getCharVar(player, 'Milestone:hearth:first') == 0
end

local function isSecondHearthMarked(player)
    return quest:getCharVar(player, 'Milestone:hearth:second') == 0
end

local function isThirdHearthMarked(player)
    return quest:getCharVar(player, 'Milestone:hearth:third') == 0
end

-- Objective coordinates: xivl-client-data:manifests/tables.json quest_marker.csv rows 11065501..11065504.
-- The hearth push circles use the native objective-trigger radius of 6.
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            bahamut.enpcClass.MAROILE,
            {
                enpc = bahamut.enpcClass.PLAYING_WITH_FIRE_HEARTH_1,
                icon = bahamut.questIcon.HIDE,
                talk = false,
                push = isFirstHearthMarked,
                when = isFirstHearthMarked,
                uniqueId = 'Etc1g1_Extinguished_Hearth_1',
            },
            {
                enpc = bahamut.enpcClass.PLAYING_WITH_FIRE_HEARTH_2,
                icon = bahamut.questIcon.HIDE,
                talk = false,
                push = isSecondHearthMarked,
                when = isSecondHearthMarked,
                uniqueId = 'Etc1g1_Extinguished_Hearth_2',
            },
            {
                enpc = bahamut.enpcClass.PLAYING_WITH_FIRE_HEARTH_3,
                icon = bahamut.questIcon.HIDE,
                talk = false,
                push = isThirdHearthMarked,
                when = isThirdHearthMarked,
                uniqueId = 'Etc1g1_Extinguished_Hearth_3',
            },
        },
        markers =
        {
            { marker = bahamut.journalMarker.playingWithFire.HEARTH_1, when = isFirstHearthMarked },
            { marker = bahamut.journalMarker.playingWithFire.HEARTH_2, when = isSecondHearthMarked },
            { marker = bahamut.journalMarker.playingWithFire.HEARTH_3, when = isThirdHearthMarked },
        },
    },
    [1] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MAROILE, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.playingWithFire.MAROILE },
    },
    [2] = {},
}

quest.onAbandonQuest = function(player)
    player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.HEATED_GALLIPOT, 1)
end

-- xivl-client-data:manifests/tables.json xtx_journalxtxFst.csv rows 215/216 use the item state and objective total.
quest.getJournalInformation = function(player)
    return bahamut.questItems.has(player, bahamut.item.HEATED_GALLIPOT) and 1 or 0, 0, 0, 0, 3
end

-- xivl-client-scripts:lua/scripts/quest/scenario/etc/etc1g1.calls.json:
-- processEventMaroileStart takes the conjurer branch and hearth total, returning accept result 1.
local function maroileStartOnTrigger(player, npc)
    local answer = callClientFunction(player, 'delegateEvent', player, getStaticActor('Etc1g1'), 'processEventMaroileStart',
        player:getClass() == bahamut.classId.CNJ and 1 or 0, 3)
    player:endEvent()
    if answer ~= 1 or not quest.canAcceptQuest(player) then
        return
    end

    -- addQuest returns nothing, so acceptance is read back before the item grant.
    player:addQuest(quest.questId)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest ~= nil then
        bahamut.questItems.giveKeyItem(player, bahamut.item.HEATED_GALLIPOT)
        bahamut.quest.refreshENpcs(activeQuest)
    end
end

local function maroileReminderOnTrigger(player, npc, activeQuest)
    bahamut.questItems.giveKeyItem(player, bahamut.item.HEATED_GALLIPOT)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent000', 3)
    player:endEvent()
end

local function newHearthOnPush(milestone)
    return function(player, npc, activeQuest)
        if not bahamut.quest.isSameRun(quest, player, activeQuest, 0) or
            quest:getCharVar(player, 'Milestone:' .. milestone) ~= 0 or
            not bahamut.questItems.has(player, bahamut.item.HEATED_GALLIPOT) then
            player:endEvent()
            return
        end

        -- Etc1g1.processBUSH runs the target hearth's von1 background scheduler.
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processBUSH')
        if not bahamut.quest.isSameRun(quest, player, activeQuest, 0) then
            player:endEvent()
            return
        end

        local lit = 1
        for _, prior in ipairs(hearthMilestones) do
            if quest:getCharVar(player, 'Milestone:' .. prior) ~= 0 then
                lit = lit + 1
            end
        end

        -- One transition persists the actor receipt, counter and final journal phase together.
        local result = quest:transition(player,
            {
                milestone = milestone,
                prog = { from = 0, to = lit == 3 and 1 or 0 },
                journal = { phase = lit == 3 and 1 or 0, counters = { [0] = lit } },
                cause = 'coroutineComplete',
            }, activeQuest)
        if result == 'applied' then
            if lit == 3 then
                attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
            end

            bahamut.quest.refreshENpcs(activeQuest)
        end

        player:endEvent()
    end
end

local function maroileClearOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.has(player, bahamut.item.HEATED_GALLIPOT) then
        bahamut.questItems.giveKeyItem(player, bahamut.item.HEATED_GALLIPOT)
    end

    if bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent010')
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
            ['Maroile'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = maroileStartOnTrigger },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog) return prog == 0 end,
        [bahamut.zone.GRIDANIA_206] = { ['Maroile'] = { onTrigger = maroileReminderOnTrigger } },
        [bahamut.zone.NORTH_SHROUD] =
        {
            ['Etc1g1_Extinguished_Hearth_1'] = { onPush = newHearthOnPush('hearth:first') },
        },
        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Etc1g1_Extinguished_Hearth_2'] = { onPush = newHearthOnPush('hearth:second') },
            ['Etc1g1_Extinguished_Hearth_3'] = { onPush = newHearthOnPush('hearth:third') },
        },
    },
    {
        check = function(player, prog) return prog == 1 end,
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Maroile'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = maroileClearOnTrigger },
        },
    },
}

return quest
