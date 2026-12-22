-----------------------------------
-- Quest: The Foreboding Forest
-- Quest ID: 110161
-- Quest Actor: Arc300
-- Seq 0: Keelty's briefing
-- Seq 1: arrival at Owl's Nest
-- Seq 2: deliver the sealed correspondence
-- Seq 3: Keelty's search
-- Seq 4: question Keelty
-- Seq 5: North Shroud ambush
-- Seq 6: speak to Keelty after the ambush
-- Seq 7: report to Nonolato
-- Seq 8: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.archer.THE_FOREBODING_FOREST, 'Quest/QuestDirectorArc30001')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/{quest-exp-rewards,quest-walkthroughs}.csv, client_quest_id 110161.
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.archer.FILLING_THE_QUIVER)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 50
end

quest.contentAreas =
{
    ambush =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Arc30001',
        content = 'SimpleContentArc30001',
        contentZoneId = bahamut.zone.NORTH_SHROUD,
        from = 'currentArea',
    },
}

-- Duty origin/return uses marker 11016106 X/Z; height and facing follow Arc200.
local ambushEntry = { x = -1602.120, y = 31.527, z = -1854.220, rot = 0.000 }

local arrivalTrigger = { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, uniqueId = 'Arc300_Owls_Nest', icon = bahamut.questIcon.HIDE, talk = false, push = true }
local ambushTrigger = { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, uniqueId = 'Arc300_Ambush_Entry', icon = bahamut.questIcon.HIDE, talk = false, push = true }
local owlsKeelty = { enpc = bahamut.enpcClass.KEELTY, uniqueId = 'Arc300_Keelty_Owls_Nest', icon = bahamut.questIcon.MAP }

-- xivl-client-data:manifests/tables.json xtx_journalxtxFst.csv rows 163..170 and quest_marker.csv rows 11016101..11016108.
-- Journal phases follow that row order; public NPC copies carry the sourced scenes.
quest.phases =
{
    [0] = { enpcs = { bahamut.enpcClass.NONOLATO, { enpc = bahamut.enpcClass.KEELTY, uniqueId = 'Keelty', icon = bahamut.questIcon.MAP } }, markers = { bahamut.journalMarker.theForebodingForest.KEELTY } },
    [1] = { enpcs = { arrivalTrigger }, markers = { bahamut.journalMarker.theForebodingForest.OWLS_NEST } },
    [2] = { enpcs = { { enpc = bahamut.enpcClass.VAIREMONT, uniqueId = 'Arc300_Vairemont', icon = bahamut.questIcon.MAP } }, markers = { bahamut.journalMarker.theForebodingForest.VAIREMONT } },
    [3] = { enpcs = { owlsKeelty }, markers = { bahamut.journalMarker.theForebodingForest.KEELTY_OWLS_NEST } },
    [4] = { enpcs = { owlsKeelty }, markers = { bahamut.journalMarker.theForebodingForest.KEELTY_QUESTION } },
    [5] = { enpcs = { ambushTrigger }, markers = { bahamut.journalMarker.theForebodingForest.AMBUSH } },
    [6] = { enpcs = { { enpc = bahamut.enpcClass.KEELTY, uniqueId = 'Arc300_Keelty_Aftermath', icon = bahamut.questIcon.MAP } }, markers = { bahamut.journalMarker.theForebodingForest.KEELTY_AFTERMATH } },
    [7] = { enpcs = { { enpc = bahamut.enpcClass.NONOLATO, icon = bahamut.questIcon.PLATE } }, markers = { bahamut.journalMarker.theForebodingForest.NONOLATO } },
    [8] = {},
}

quest.onAbandonQuest = function(player)
    player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.SEALED_CORRESPONDENCE, 1)
end

quest.onCompleteQuest = function(player)
    player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.SEALED_CORRESPONDENCE, 1)
end

quest.onEventStarted = function(player)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest ~= nil then
        dismissNowLoadingVeil(player, activeQuest)
        activeQuest:updateENpcs()
    end

    player:endEvent()
end

-- Event contracts: xivl-client-scripts:lua/registry.json, quest/scenario/arc/arc300.
local function nonolatoStartOnTrigger(player)
    local answer = callClientFunction(player, 'delegateEvent', player, getStaticActor('Arc300'), 'processEventNonolatoStart')
    player:endEvent()
    if answer ~= 1 or not quest.canAcceptQuest(player) then return end

    player:addQuest(quest.questId)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest ~= nil then
        bahamut.questItems.giveKeyItem(player, bahamut.item.SEALED_CORRESPONDENCE)
        bahamut.quest.refreshENpcs(activeQuest)
    end
end

local function nonolatoReminderOnTrigger(player, npc, activeQuest)
    bahamut.questItems.giveKeyItem(player, bahamut.item.SEALED_CORRESPONDENCE)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent007')
    player:endEvent()
end

local function newScene(eventName, from, to, phase, milestone)
    return function(player, npc, activeQuest)
        -- A saved delivery receipt also removes a letter left by an interrupted inventory write.
        if from >= 20 then
            player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.SEALED_CORRESPONDENCE, 1)
        end

        callClientFunction(player, 'delegateEvent', player, activeQuest, eventName)
        quest:advanceOwned(player, activeQuest, from, to, phase, milestone)
        player:endEvent()
    end
end

local function vairemontOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.giveKeyItem(player, bahamut.item.SEALED_CORRESPONDENCE) then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent020')
    if quest:advanceOwned(player, activeQuest, 15, 20, 3, 'letter:delivered') then
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.SEALED_CORRESPONDENCE, 1)
    end

    player:endEvent()
end

local function ambushOnPush(player, npc, activeQuest)
    -- processEvent040 owns worldMaster 51030 and returns 1 only on admission.
    local from = quest:getProg(player)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent040')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    if from == 30 and not quest:advanceOwned(player, activeQuest, 30, 40, 5, 'ambush:entered') then return end

    quest:enterContent(player, 'ambush', ambushEntry)
end

-- The reward answers only while the player is again an Archer of the offer
-- level; a class change pauses the quest instead of paying the new active class.
local function nonolatoClearOnTrigger(player, npc, activeQuest)
    if bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    -- Arc300's recovered contract has no identified terminal method; use the inherited reward presentation.
    -- The inherited reward presentation uses the existing class-quest argument shape.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', 3420, 1, 1, 2)
    if bahamut.quest.isSameRun(quest, player, activeQuest, 50) and quest:meetsLevelRequirement(player) then
        quest:transition(player,
            {
                milestone = 'completion:event',
                prog = { from = 50, to = 60 },
                journal = { phase = 8 },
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
            ['Nonolato'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = nonolatoStartOnTrigger,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog) return prog == 0 end,
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Nonolato'] = { onTrigger = nonolatoReminderOnTrigger },
            ['Keelty'] = { onTrigger = newScene('processEvent010', 0, 10, 1, 'keelty:briefed') },
        },
    },
    { check = function(player, prog) return prog == 10 end, [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] = { ['Arc300_Owls_Nest'] = { onPush = newScene('processEvent015', 10, 15, 2, 'owlsNest:arrived') } } },
    { check = function(player, prog) return prog == 15 end, [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] = { ['Arc300_Vairemont'] = { onTrigger = vairemontOnTrigger } } },
    { check = function(player, prog) return prog == 20 end, [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] = { ['Arc300_Keelty_Owls_Nest'] = { onTrigger = newScene('processEvent027', 20, 27, 4, 'keelty:search') } } },
    {
        check = function(player, prog) return prog == 27 end,
        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Arc300_Keelty_Owls_Nest'] = { onTrigger = newScene('processEvent030', 27, 30, 5, 'keelty:questioned') },
        },
    },
    { check = function(player, prog) return prog == 30 or prog == 40 end,                           [bahamut.zone.NORTH_SHROUD] = { ['Arc300_Ambush_Entry'] = { onPush = ambushOnPush } } },
    { check = function(player, prog) return prog == 45 end,                                         [bahamut.zone.NORTH_SHROUD] = { ['Arc300_Keelty_Aftermath'] = { onTrigger = newScene('processEvent050', 45, 50, 7, 'keelty:echo') } } },
    { check = function(player, prog) return prog == 50 and quest:meetsLevelRequirement(player) end, [bahamut.zone.GRIDANIA_206] = { ['Nonolato'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = nonolatoClearOnTrigger } } },
}

return quest
