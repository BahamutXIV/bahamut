-----------------------------------
-- Quest: Joining the Spirit
-- Quest ID: 110813
-- Quest Actor: Etc103
-- Wiki: https://bahamut.miraheze.org/wiki/Joining_the_Spirit
-- Seq 0: learn Fingerprints of the Gods and gather a catalyst
-- Seq 1: report to Kokosamu
-- Seq 2: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.side.JOINING_THE_SPIRIT)

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-client-data:manifests/tables.json quest_new_reward.csv row 110813, EXP rate 6 at level 18: ceil(13000 * 6 / 100) = 780.
    ['completion:event'] = { exp = 780 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

-- The report pays only an active Disciple of the Land of the offer level; another class keeps the receipt.
quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1 and quest:getCharVar(player, 'Milestone:catalyst:award') == 1 and
        quest:meetsLevelRequirement(player)
end

-- Kokosamu: sql/actor_class.sql class 1001729; xivl-client-data:manifests/tables.json quest_marker.csv rows 11211201/11211202.
quest.phases =
{
    [0] = { enpcs = { 1001729 }, markers = { 11211202 } },
    [1] = { enpcs = { { enpc = 1001729, icon = bahamut.questIcon.PLATE } }, markers = { 11211201 } },
    [2] = {},
}

-- xivl-client-scripts:docs/joining-spirit-objective-contract.md, "Client methods and progress limit":
-- processEventKokosamuStart returns 1 on acceptance.
local function kokosamuStartOnTrigger(player, npc)
    local answer = callClientFunction(player, 'delegateEvent', player, getStaticActor('Etc103'), 'processEventKokosamuStart')
    player:endEvent()
    if answer ~= 1 or not quest.canAcceptQuest(player) then
        return
    end

    player:addQuest(quest.questId)
    local activeQuest = player:getQuest(quest.questId)
    if activeQuest ~= nil then
        -- xivl-client-data:manifests/tables.json quest_new_reward.csv row 110813 teaches action 29742.
        player:learnCommand(bahamut.action.FINGERPRINTS_OF_THE_GODS)
        bahamut.quest.refreshENpcs(activeQuest)
    end
end

local function kokosamuReminderOnTrigger(player, npc, activeQuest)
    player:learnCommand(bahamut.action.FINGERPRINTS_OF_THE_GODS)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_000')
    player:endEvent()
end

local function kokosamuClearOnTrigger(player, npc, activeQuest)
    if not quest.canCompleteQuest(player) or
        bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_005')
    if bahamut.quest.isSameRun(quest, player, activeQuest, 1) and quest.canCompleteQuest(player) then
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
        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Kokosamu'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = kokosamuStartOnTrigger },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog) return prog == 0 end,
        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Kokosamu'] = { onTrigger = kokosamuReminderOnTrigger },
        },
    },
    {
        check = function(player, prog) return prog == 1 end,
        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Kokosamu'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = kokosamuClearOnTrigger },
        },
    },
}

return quest
