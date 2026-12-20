-----------------------------------
-- Quest: Appetite for Destruction
-- Quest ID: 111606
-- Quest Actor: Com0g6
-- Wiki: https://bahamut.miraheze.org/wiki/Appetite_for_Destruction
-- Seq 0: receive Lewin's briefing in Stillglade Fane
-- Seq 1: defeat the Nine Ivies diremites
-- Seq 2: speak with Cid in Stillglade Fane
-- Seq 3: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION, 'Quest/SimpleQuestBattle/QuestDirectorCom0g601')

quest.flags = { BattleSceneDone = 0 }

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (111606).
    -- xivl-client-data:docs/grand-company-reward-rows.md (quest_new_reward row 111606 = 300 Serpent Seals, item 1000202);
    -- no reward-window capture.
    ['completion:event'] = { exp = 1891, seal_company = bahamut.grandCompany.TWIN_ADDER, seal_amount = 300 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR) and
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.TWIN_ADDER)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 40
end

quest.contentAreas =
{
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0g601',
        content = 'SimpleContentCom0g601',
        contentZoneId = bahamut.zone.EAST_SHROUD,
        from = 'currentArea',
        -- The field battle admits its owner and two helpers.
        maxPartySize = 3,
    },
}

-- Server progression and markers reconstruct the campaign objectives.
quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.COM0G6_STILLGLADE_ENTRY, talk = false, push = true }, bahamut.enpcClass.LEWIN },
        markers = { bahamut.journalMarker.appetiteForDestruction.STILLGLADE_ENTRY, bahamut.journalMarker.appetiteForDestruction.LEWIN },
    },
    [1] = { enpcs = { { enpc = bahamut.enpcClass.COM0G6_BATTLE_ENTRY, talk = false, push = true } }, markers = { bahamut.journalMarker.appetiteForDestruction.BATTLE_ENTRY } },
    [2] =
    {
        enpcs = { { enpc = bahamut.enpcClass.COM0G6_STILLGLADE_ENTRY, talk = false, push = true }, { enpc = bahamut.enpcClass.CID, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.appetiteForDestruction.STILLGLADE_RETURN, bahamut.journalMarker.appetiteForDestruction.CID },
    },
    [3] = {},
}

quest.afterWarpDirector = 'AfterQuestWarpDirector'

local function playBattleConclusion(player, activeQuest)
    if quest:getFlag(player, 'BattleSceneDone') then
        return true
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventNq')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return false
    end

    quest:setFlag(player, 'BattleSceneDone', true)
    quest:setCharVar(player, 'VictoryNoticePending', 0)
    return true
end

quest.onNotice = function(player, activeQuest, target)
    dismissNowLoadingVeil(player, activeQuest)
    if quest:getCharVar(player, 'VictoryNoticePending') == 1 and
        bahamut.quest.isSameRun(quest, player, activeQuest, 30) and
        playBattleConclusion(player, activeQuest) then
        quest:setCharVar(player, 'VictoryNoticePending', 0)
    end

    player:endEvent()
end

quest.onEventStarted = quest:eventStartedWhileValid()

local function advanceTo(player, activeQuest, from, to, phase, milestone, complete)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, from) then
        return false
    end

    -- The scene handle guards run identity; this hook's fresh handle owns writes.
    local result = quest:transition(player,
        {
            milestone = milestone,
            prog = { from = from, to = to },
            journal = { phase = phase },
            cause = 'coroutineComplete',
            complete = complete,
        })
    if result == 'applied' then
        player:getQuest(quest.questId):updateENpcs()
    end

    return result == 'applied' or result == 'queued' or result == 'alreadyApplied'
end

-- Client events: xivl-client-scripts:lua/registry.json (Com0g6).
local function fulkeStartOnTrigger(player, npc, activeQuest)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest or getStaticActor('Com0g6'), 'processEventStart')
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

    advanceTo(player, activeQuest, 0, 10, 0, 'orders:accepted')
    return true
end

local function fieldOnPush(player, npc, activeQuest)
    local entrants = quest:getContentEntrants(player, 'field')
    local pos = player:getPos()
    if entrants == nil or player:isDead() or player:getPrivateArea() ~= nil or
        not bahamut.utils.withinPost(pos, bahamut.companyFieldPosts.appetiteForDestruction, 14, 6) then
        player:endEvent()
        return
    end

    -- Field entry uses the inherited ScenarioBaseClass join prompt.
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 20) then
        return
    end

    quest:enterContent(player, 'field', bahamut.companyFieldPosts.appetiteForDestruction, entrants)
end

local function stillgladeFaneOnPush(player, npc, activeQuest)
    local prog = quest:getProg(player)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, prog) then
        return
    end

    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, -353.050, 6.250, -1697.390, 0.774)
end

local function lewinOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventLewin', 0, 0)
    local advanced = advanceTo(player, activeQuest, 10, 20, 1, 'lewin:briefed')
    player:endEvent()
    if advanced or not player:hasQuest(quest.questId) then
        getWorldManager():warpToPublicArea(player, -327.300, 8.000, -1671.060, 0.000)
    end
end

local function cidOnTrigger(player, npc, activeQuest)
    -- A dropped victory notice can replay its scene at the final conversation.
    if not playBattleConclusion(player, activeQuest) then
        player:endEvent()
        return
    end

    -- Sibling completion supplies the client's familiarity enum.
    local limsa = player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.CERULEUM_SHOCK)
    local uldah = player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.KNOW_YOUR_ENEMY)
    local history = limsa and (uldah and 4 or 1) or (uldah and 2 or 3)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventClear', history)
    local settled = advanceTo(player, activeQuest, 30, 40, 3, 'completion:event', true)
    player:endEvent()
    if settled or not player:hasQuest(quest.questId) then
        getWorldManager():warpToPublicArea(player, -327.300, 8.000, -1671.060, 0.000)
    end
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
            return prog == 10 or prog == 30
        end,
        [bahamut.zone.GRIDANIA_206] = { ['Com0g6_Stillglade_Entry'] = { onPush = stillgladeFaneOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 10
        end,
        [bahamut.zone.GRIDANIA_206] = { ['Com0g6_Lewin'] = { onTrigger = lewinOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 20
        end,
        [bahamut.zone.EAST_SHROUD] = { ['Com0g6_Battle_Entry'] = { onPush = fieldOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 30
        end,
        [bahamut.zone.GRIDANIA_206] = { ['Com0g6_Cid'] = { onTrigger = cidOnTrigger } },
    },
}

return quest
