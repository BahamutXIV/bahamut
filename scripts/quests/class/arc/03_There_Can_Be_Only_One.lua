-----------------------------------
-- Quest: There Can Be Only One
-- Quest ID: 110162
-- Quest Actor: Arc306
-- Seq 0: find Keelty
-- Seq 1: escape to safety
-- Seq 2: return to Keelty
-- Seq 3: defeat Siward
-- Seq 4: return to the guild
-- Seq 5: Keelty's confession
-- Seq 6: report to Nonolato
-- Seq 7: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.archer.THERE_CAN_BE_ONLY_ONE, 'Quest/QuestDirectorArc30601')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/{quest-exp-rewards,quest-walkthroughs}.csv, client_quest_id 110162.
    ['completion:event'] = { exp = 4720, gil = 36000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.archer.THE_FOREBODING_FOREST)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 50
end

quest.contentAreas =
{
    escape =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Arc30601',
        content = 'SimpleContentArc30601',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        director = 'Quest/QuestDirectorArc30601',
        from = 'currentArea',
    },
    duel =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Arc30602',
        content = 'SimpleContentArc30602',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        director = 'Quest/QuestDirectorArc30602',
        from = 'currentArea',
    },
}

-- Origins use marker 11016206/11016202 X/Z, height 5 and facing 0; these are not retail duty placements.
local escapeEntry = { x = -383.130, y = 5.000, z = -542.290, rot = 0.000 }
local duelEntry = { x = -412.367, y = 5.000, z = -445.510, rot = 0.000 }

local forestTrigger = { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, uniqueId = 'Arc306_Keelty_Search', icon = bahamut.questIcon.HIDE, talk = false, push = true }
local guildTrigger = { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, uniqueId = 'Arc306_Guild_Return', icon = bahamut.questIcon.HIDE, talk = false, push = true }

-- xivl-client-data:manifests/tables.json xtx_journalxtxFst.csv rows 171..176; quest_marker.csv rows 11016201..11016206.
-- Journal phases follow that row order; the guild scenes use the public NPC copies.
quest.phases =
{
    [0] = { enpcs = { forestTrigger }, markers = { bahamut.journalMarker.thereCanBeOnlyOne.SEARCH } },
    [1] = { enpcs = { forestTrigger }, markers = { bahamut.journalMarker.thereCanBeOnlyOne.ESCAPE } },
    [2] = { enpcs = { forestTrigger }, markers = { bahamut.journalMarker.thereCanBeOnlyOne.RETURN } },
    [3] = { enpcs = { forestTrigger }, markers = { bahamut.journalMarker.thereCanBeOnlyOne.RETURN } },
    [4] = { enpcs = { guildTrigger }, markers = { bahamut.journalMarker.thereCanBeOnlyOne.GUILD } },
    [5] = { enpcs = { { enpc = bahamut.enpcClass.KEELTY, uniqueId = 'Keelty', icon = bahamut.questIcon.MAP } }, markers = { bahamut.journalMarker.thereCanBeOnlyOne.KEELTY } },
    [6] = { enpcs = { { enpc = bahamut.enpcClass.NONOLATO, icon = bahamut.questIcon.PLATE } }, markers = { bahamut.journalMarker.thereCanBeOnlyOne.NONOLATO } },
    [7] = {},
}

quest.onEventStarted = function(player)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest ~= nil then
        dismissNowLoadingVeil(player, activeQuest)
        activeQuest:updateENpcs()
    end

    player:endEvent()
end

local function nonolatoStartOnTrigger(player)
    local answer = callClientFunction(player, 'delegateEvent', player, getStaticActor('Arc306'), 'processEventNonolatoStart')
    player:endEvent()
    if answer ~= 1 or not quest.canAcceptQuest(player) then return end

    player:addQuest(quest.questId)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest ~= nil then bahamut.quest.refreshENpcs(activeQuest) end
end

local function forestOnPush(player, npc, activeQuest)
    local from = quest:getProg(player)
    local escape = from == 0 or from == 10
    -- Arc306's scenes return no result. The inherited confirmation supplies admission.
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, from) then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, escape and 'processEvent010' or 'processEvent020')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then return end

    if from == 0 and not quest:advanceOwned(player, activeQuest, 0, 10, 1, 'escape:entered') then return end

    if from == 20 and not quest:advanceOwned(player, activeQuest, 20, 30, 3, 'duel:entered') then return end

    quest:enterContent(player, escape and 'escape' or 'duel', escape and escapeEntry or duelEntry)
end

local function guildOnPush(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent030')
    quest:advanceOwned(player, activeQuest, 40, 45, 5, 'guild:returned')
    player:endEvent()
end

local function keeltyOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent040')
    quest:advanceOwned(player, activeQuest, 45, 50, 6, 'keelty:confession')
    player:endEvent()
end

-- The reward answers only while the player is again an Archer of the offer
-- level; a class change pauses the quest instead of paying the new active class.
local function nonolatoClearOnTrigger(player, npc, activeQuest)
    if bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent050')
    if bahamut.quest.isSameRun(quest, player, activeQuest, 50) and quest:meetsLevelRequirement(player) then
        quest:transition(player,
            {
                milestone = 'completion:event',
                prog = { from = 50, to = 60 },
                journal = { phase = 7 },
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
    { check = function(player, prog) return prog == 0 or prog == 10 or prog == 20 or prog == 30 end, [bahamut.zone.CENTRAL_SHROUD] = { ['Arc306_Keelty_Search'] = { onPush = forestOnPush } } },
    { check = function(player, prog) return prog == 40 end,                                          [bahamut.zone.GRIDANIA_206] = { ['Arc306_Guild_Return'] = { onPush = guildOnPush } } },
    { check = function(player, prog) return prog == 45 end,                                          [bahamut.zone.GRIDANIA_206] = { ['Keelty'] = { onTrigger = keeltyOnTrigger } } },
    { check = function(player, prog) return prog == 50 and quest:meetsLevelRequirement(player) end,  [bahamut.zone.GRIDANIA_206] = { ['Nonolato'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = nonolatoClearOnTrigger } } },
}

return quest
