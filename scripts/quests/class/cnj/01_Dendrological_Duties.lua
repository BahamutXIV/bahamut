-----------------------------------
-- Quest: Dendrological Duties
-- Quest ID: 110260
-- Quest Actor: Cnj200
-- Wiki: https://bahamut.miraheze.org/wiki/Dendrological_Duties
-- Seq 0: Soileine sends the conjurer to Brother Telent
-- Seq 10: Telent's charge: cull the coywolves east of Blue Badger Gate
-- Seq 20: report the culling to Telent
-- Seq 30: Soileine's reward
-- Seq 40: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.conjurer.DENDROLOGICAL_DUTIES, 'Quest/QuestDirectorCnj20001')

quest.rewards =
{
    -- The guild linkpearl comes with the offer in retail; acceptance is no transition, so the briefing carries it.
    ['telent:briefed'] = { npcLinkshells = { bahamut.npcLinkshell.STILLGLADE_FANE } },
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 110260).
    -- 1.23b pays EXP, gil and the radical; guild marks are not part of this patch.
    ['completion:event'] = { exp = 1760, gil = 20000, items = { { itemId = bahamut.item.YEW_RADICAL } } },
}

-- The offer waits on any city-state's level 13 story quest.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        (player:hasCompletedQuest(bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET) or
            player:hasCompletedQuest(bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS) or
            player:hasCompletedQuest(bahamut.quest.mainScenario.CALAMITY_COMETH))
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 30
end

quest.contentAreas =
{
    coywolves =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Cnj20001',
        content = 'SimpleContentCnj20001',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        from = 'currentArea',
    },
}

-- The Central Shroud destination of marker 11026002, where the culling lands.
local cullingEntry = { x = 726.000, y = 31.795, z = -850.000, rot = 0.000 }

-- Telent's own spawn at Stillglade Fane, where the culling returns.
local telentPost = { x = -354.234, y = 6.244, z = -1697.720, rot = 0.760 }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.TELENT, icon = bahamut.questIcon.MAP }, bahamut.enpcClass.SOILEINE },
        markers = { bahamut.journalMarker.dendrologicalDuties.TELENT },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.TELENT, icon = bahamut.questIcon.MAP }, bahamut.enpcClass.SOILEINE },
        markers = { bahamut.journalMarker.dendrologicalDuties.OBJECTIVE },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.TELENT, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.dendrologicalDuties.TELENT2 },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.SOILEINE, icon = bahamut.questIcon.PLATE }, bahamut.enpcClass.TELENT },
        markers = { bahamut.journalMarker.dendrologicalDuties.SOILEINE },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 10,
        content = 'SimpleContentCnj20001',
        -- cnj20020 fades in after a warp and the post-culling talks follow it, so it closes the duty.
        aftermathEvent = 'processEvent020',
        to = 20,
        milestone = 'coywolves:culled',
        landing = telentPost,
        zone = bahamut.zone.GRIDANIA_206,
    })

-- Event names: xivl-client-scripts:lua/registry.json (Cnj200 entries).
local soileineOfferOnTrigger = quest:offerStep('processEventSoileineStart', 'Cnj200')

-- The briefing and every later talk end in the join prompt, so a declined or
-- lost culling is retried from Telent. Prog moves only once the scene closes.
local function telentOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if progFrom == 0 then
        quest:delegate(player, activeQuest, 'processEvent015')
    end

    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    if progFrom == 0 and quest:advanceTo(player, 10, 'telent:briefed') ~= 'applied' then
        return
    end

    if answer == 1 then
        quest:enterContent(player, 'coywolves', cullingEntry)
    end
end

local telentReportOnTrigger = quest:sceneStep('processEvent030', 30, 'telent:report')

local soileineRewardOnTrigger = quest:completeAfterScene('processEvent040', 40)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Man0g1_Soileine'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = soileineOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0 or prog == 10
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Man0g1_Soileine'] = quest:progressEvent('processEvent010_2'),
            ['Telent'] = { onTrigger = telentOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Telent'] = { onTrigger = telentReportOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 30 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Telent'] = quest:progressEvent('processEvent030_2'),
            ['Man0g1_Soileine'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = soileineRewardOnTrigger,
            },
        },
    },
}

return quest
