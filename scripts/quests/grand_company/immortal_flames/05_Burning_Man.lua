-----------------------------------
-- Quest: Burning Man
-- Quest ID: 111805
-- Quest Actor: Com0u5
-- Wiki: https://bahamut.miraheze.org/wiki/Burning_Man
-- Seq 0: accept Aubrey's orders
-- Seq 10: defeat the Maelstrom ambush at the Vesper Bay ferry docks
-- Seq 20: speak with Thancred in the docks instance
-- Seq 25: speak with Urianger in the docks instance
-- Seq 30: report to Aubrey
-- Seq 40: attend Raubahn's address on the Royal Promenade
-- Seq 50: speak with Thancred on the Royal Promenade
-- Seq 60: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.immortalFlames.BURNING_MAN, 'Quest/SimpleQuestBattle/QuestDirectorCom0u501')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (111805).
    -- The reward window and log award 300 Flame Seals (Vi9uSWl11oc 22:30, XEmYntOPJSg 10:54, KoMcba0_vf8 8:53).
    ['completion:event'] = { exp = 1891, seal_company = bahamut.grandCompany.IMMORTAL_FLAMES, seal_amount = 300 },
}

-- Gap: retail also requires the other companies' early quests and answers with
-- processEventAubreyHint otherwise; that gate is not implemented.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.ARMS_RACE) and
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.IMMORTAL_FLAMES)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 60
end

quest.contentAreas =
{
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0u501',
        content = 'SimpleContentCom0u501',
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
        -- The field battle admits its owner and two helpers.
        maxPartySize = 3,
    },
}

-- Server copies, no tracked evidence names the retail instances.
local docksPrivateAreaType = 6
local promenadePrivateAreaType = 12
-- Calibration rotation: retail lands just inside the gate facing the tunnel
-- (XEmYntOPJSg 00:29, Vi9uSWl11oc 11:29, KoMcba0_vf8 2:38).
local docksReturn = { x = -2166.420, y = 14.394, z = -426.450, rot = 1.571 }
-- The Royal Promenade post, both the instance re-entry and the completion return.
local promenadePost = { x = -105.300, y = 222.010, z = 194.830, rot = 0.000 }
-- Raubahn's address leaves the player beside Thancred in the instance.
local addressLanding = { x = -110.319, y = 224.000, z = 212.385, rot = -0.253 }

local function prog20(player, prog)
    return prog == 20
end

local function prog25(player, prog)
    return prog == 25
end

-- Progression and marker bindings reconstruct the campaign objectives. The trigger
-- push circles are the class's shared radius 6 (calibration, not retail).
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0u5_Battle_Entry' },
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },
        markers = { bahamut.journalMarker.burningMan.BATTLE_ENTRY },
    },
    -- Prog 20 and 25 share journal phase 1; retail plays Thancred before Urianger
    -- (Vi9uSWl11oc 9:14-10:43, 39DYCIm9NxY 6:31-7:25, KoMcba0_vf8 1:38-2:06).
    [1] =
    {
        enpcs =
        {
            -- The trigger re-arms so a player outside the docks instance can return to it.
            -- The talkers are scoped to the docks rows; a class-wide Urianger row would also
            -- mark the Com0l5 and Com0g5 placements.
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,  push = true,                      uniqueId = 'Com0u5_Battle_Entry' },
            { enpc = bahamut.enpcClass.THANCRED_DOCK,     icon = bahamut.questIcon.MAP,  when = prog20, uniqueId = 'Com0u5_Thancred_Dock' },
            { enpc = bahamut.enpcClass.URIANGER_1060009,  icon = bahamut.questIcon.MAP,  when = prog25, uniqueId = 'Com0u5_Urianger_Dock' },
        },
        markers =
        {
            { marker = bahamut.journalMarker.burningMan.THANCRED_DOCK, when = prog20 },
            { marker = bahamut.journalMarker.burningMan.URIANGER,      when = prog25 },
        },
    },
    [2] =
    {
        -- Retail shows Aubrey's talk '!' at the report (Vi9uSWl11oc 13:48, XEmYntOPJSg 1:45).
        enpcs = { { enpc = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.burningMan.AUBREY },
    },
    [3] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0u5_Royal_Promenade' },
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },
        markers = { bahamut.journalMarker.burningMan.ROYAL_PROMENADE },
    },
    [4] =
    {
        enpcs =
        {
            -- Retail draws a blue orb '!' on Thancred here (Vi9uSWl11oc 20:51, XEmYntOPJSg 8:47).
            { enpc = bahamut.enpcClass.THANCRED_DOCK,     icon = bahamut.questIcon.PLATE, uniqueId = 'Com0u5_Thancred_Final' },
            -- Re-armed so a player outside the Promenade instance can return to it.
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE,  talk = false,                      push = true, uniqueId = 'Com0u5_Royal_Promenade' },
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },
        markers = { bahamut.journalMarker.burningMan.THANCRED },
    },
    [5] = {},
}

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onNotice = function(player, activeQuest, target)
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()
end

quest.onEventStarted = quest:eventStartedWhileValid()

quest.getJournalInformation = function(player)
    return { 0, 0, 0, 0, 0 }
end

-- Client events: xivl-client-scripts:lua/registry.json (Com0u5).
local function aubreyStartOnTrigger(player, npc, activeQuest)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest or getStaticActor('Com0u5'), 'processEventAubreyStart')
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

    quest:advanceFresh(player, activeQuest, 0, 10, 0, 'orders:accepted')
    return true
end

-- Calibration, not retail: the retail refusal text is unidentified.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

local function fieldOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), bahamut.companyFieldPosts.burningMan, 14, 6) then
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

    -- Retail asks "Duty calls" (Vi9uSWl11oc 7:00, KoMcba0_vf8 0:34).
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    quest:enterContent(player, 'field', bahamut.companyFieldPosts.burningMan, entrants)
end

-- Calibration, not retail: a player outside an instance the quest still needs is asked back in.
local function docksReturnOnPush(player, npc, activeQuest)
    local prog = quest:getProg(player)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), bahamut.companyFieldPosts.burningMan, 14, 6) then
        player:endEvent()
        return
    end

    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'instanceAreaJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, prog) then
        return
    end

    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', docksPrivateAreaType,
        bahamut.companyFieldPosts.burningMan.x, bahamut.companyFieldPosts.burningMan.y,
        bahamut.companyFieldPosts.burningMan.z, bahamut.companyFieldPosts.burningMan.rot)
end

-- Thancred's talk ends sending the player to Urianger; the step is hidden in journal phase 1.
local function thancredDockOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent010')
    player:endEvent()
    quest:advanceFresh(player, activeQuest, 20, 25, 1, 'thancred:briefed')
end

-- Retail loads back to the public docks after Urianger's last line (XEmYntOPJSg 00:23-00:29).
local function uriangerDockOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent015')
    player:endEvent()
    if quest:advanceFresh(player, activeQuest, 25, 30, 2, 'dock:reported') and player:getPrivateArea() ~= nil then
        getWorldManager():warpToPublicArea(player, docksReturn.x, docksReturn.y, docksReturn.z, docksReturn.rot)
    end
end

local function aubreyReportOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent020')
    player:endEvent()
    quest:advanceFresh(player, activeQuest, 30, 40, 3, 'aubrey:reported')
end

-- processEvent025 plays com0u610 and fades in after the warp
-- (xivl-client-scripts:docs/quest-event-client-contracts.md, Com0u5.processEvent025).
local function royalPromenadeOnPush(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent025')
    player:endEvent()
    if quest:advanceFresh(player, activeQuest, 40, 50, 4, 'ceremony:attended') then
        quest:kickNoticeDirector(player)
        getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', promenadePrivateAreaType,
            addressLanding.x, addressLanding.y, addressLanding.z, addressLanding.rot)
    end
end

local function promenadeReturnOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil then
        player:endEvent()
        return
    end

    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'instanceAreaJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 50) then
        return
    end

    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', promenadePrivateAreaType,
        promenadePost.x, promenadePost.y, promenadePost.z, promenadePost.rot)
end

-- arg4 1 selects the lines for a player who has finished the other two companies'
-- fifth quests, by the matching branches of Com0l5 and Com0g5.
local function thancredFinalOnTrigger(player, npc, activeQuest)
    local servedAll = player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent030', servedAll and 1 or 0)
    -- A refused settlement aborts the rest of the batch, so the event ends first.
    player:endEvent()
    local settled = quest:advanceFresh(player, activeQuest, 50, 60, 5, 'completion:event', true)
    -- Retail loads back to the public Promenade after the reward (XEmYntOPJSg 11:04).
    if (settled or not player:hasQuest(quest.questId)) and player:getPrivateArea() ~= nil then
        getWorldManager():warpToPublicArea(player, promenadePost.x, promenadePost.y, promenadePost.z, promenadePost.rot)
    end
end

-- The dock bystander copies keep their phase 1 lines across Prog 20 and 25.
local dockBystanders =
{
    ['Com0u5_Taylor'] = quest:progressEvent('processEvent010_4'),
    ['Com0u5_Spiraling_Path'] = quest:progressEvent('processEvent010_5'),
    ['Com0u5_Walhbert'] = quest:progressEvent('processEvent010_6'),
    ['Com0u5_Battle_Entry'] = { onPush = docksReturnOnPush },
}

-- Retail arbitration between Aubrey's offers is unknown. The orders outrank It Kills
-- with Fire's default-tier offer, so the two offers never tie.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,
        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = aubreyStartOnTrigger },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = { onTrigger = aubreyStartOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 10
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = quest:progressEvent('processEvent000_2') },
        [bahamut.zone.WESTERN_THANALAN] = { ['Com0u5_Battle_Entry'] = { onPush = fieldOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 20 or prog == 25
        end,
        [bahamut.zone.WESTERN_THANALAN] = dockBystanders,
    },
    {
        check = function(player, prog)
            return prog == 20
        end,
        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Com0u5_Thancred_Dock'] = { onTrigger = thancredDockOnTrigger },
            ['Com0u5_Urianger_Dock'] = quest:progressEvent('processEvent010_3'),
        },
    },
    {
        check = function(player, prog)
            return prog == 25
        end,
        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Com0u5_Thancred_Dock'] = quest:progressEvent('processEvent010_2'),
            ['Com0u5_Urianger_Dock'] = { onTrigger = uriangerDockOnTrigger },
        },
    },
    {
        check = function(player, prog)
            return prog == 30
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = { onTrigger = aubreyReportOnTrigger } },
        -- The 015_2/015_3/015_4 speakers follow the 010_4/010_5/010_6 order.
        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Taylor'] = quest:progressEvent('processEvent015_2'),
            ['Spiraling path'] = quest:progressEvent('processEvent015_3'),
            ['Walhbert'] = quest:progressEvent('processEvent015_4'),
        },
    },
    {
        check = function(player, prog)
            return prog == 40
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = quest:progressEvent('processEvent020_2') },
        [bahamut.zone.ULDAH_209] = { ['Com0u5_Royal_Promenade'] = { onPush = royalPromenadeOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 50
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = quest:progressEvent('processEvent020_3') },
        [bahamut.zone.ULDAH_209] =
        {
            ['Com0u5_Royal_Promenade'] = { onPush = promenadeReturnOnPush },
            ['Com0u5_Thancred_Final'] = { onTrigger = thancredFinalOnTrigger },
            ['Com0u5_Sophiane'] = quest:progressEvent('processEvent030_2'),
            ['Com0u5_Blanhylt'] = quest:progressEvent('processEvent030_3'),
            ['Com0u5_Aleyn'] = quest:progressEvent('processEvent030_4'),
            ['Com0u5_Ufhiroh'] = quest:progressEvent('processEvent030_5'),
            ['Com0u5_Sedodo'] = quest:progressEvent('processEvent030_6'),
        },
    },
}

return quest
