-----------------------------------
-- Quest: Know Your Enemy
-- Quest ID: 111806
-- Quest Actor: Com0u6
-- Wiki: https://bahamut.miraheze.org/wiki/Know_Your_Enemy
-- Seq 0: accept Aubrey's orders
-- Seq 10: take a Wellhead Lift to the airship landing and speak with E'bolaff
-- Seq 20: defeat Charledore the Steadfast in Western Thanalan
-- Seq 30: return to the airship landing and speak with Cid
-- Seq 40: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.immortalFlames.KNOW_YOUR_ENEMY, 'Quest/SimpleQuestBattle/QuestDirectorCom0u601')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (111806).
    -- quest_new_reward row 111806 lists 300 Flame Seals
    -- (xivl-client-data:docs/grand-company-reward-rows.md); no reward-window capture.
    ['completion:event'] = { exp = 1891, seal_company = bahamut.grandCompany.IMMORTAL_FLAMES, seal_amount = 300 },
}

local function hasEarnedOrders(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.BURNING_MAN) and
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.IMMORTAL_FLAMES)
end

-- processEvent_hint sends the player to Merlwyb's and Kan-E-Senna's speeches
-- (xivl-client-scripts:data/quest_contracts.json, Com0u6), read as both sibling fifth quests.
local function hasAttendedSpeeches(player)
    return player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR)
end

quest.canAcceptQuest = function(player)
    return hasEarnedOrders(player) and hasAttendedSpeeches(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 40
end

quest.contentAreas =
{
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0u601',
        content = 'SimpleContentCom0u601',
        contentZoneId = bahamut.zone.WESTERN_THANALAN,
        from = 'currentArea',
        -- The field battle admits its owner and two helpers.
        maxPartySize = 3,
    },
}

-- A server copy, no tracked evidence names the retail landing instance.
local landingPrivateAreaType = 13
-- The public lift arrival at the airship landing (Wellhead_Lift_Lvl1 and Lvl2 floor 2).
local landingArrival = { x = -121.600, y = 269.800, z = 135.280, rot = -0.268 }

-- Progression and marker bindings reconstruct the campaign objectives.
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.EBOLAFF, icon = bahamut.questIcon.MAP, uniqueId = 'Com0u6_Ebolaff' },
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },
        markers =
        {
            bahamut.journalMarker.knowYourEnemy.EBOLAFF,
            bahamut.journalMarker.knowYourEnemy.WELLHEAD_LIFT_LVL1,
            bahamut.journalMarker.knowYourEnemy.WELLHEAD_LIFT_LVL2,
            bahamut.journalMarker.knowYourEnemy.WELLHEAD_LIFT_LVL3,
        },
    },
    [1] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0u6_Battle_Entry' } },
        markers = { bahamut.journalMarker.knowYourEnemy.BATTLE_ENTRY },
    },
    [2] =
    {
        -- The blue orb turn-in, as the sibling sixth quests draw on Cid.
        enpcs = { { enpc = bahamut.enpcClass.CID, icon = bahamut.questIcon.PLATE, uniqueId = 'Com0u6_Cid_Landing' } },
        markers =
        {
            bahamut.journalMarker.knowYourEnemy.CID,
            bahamut.journalMarker.knowYourEnemy.WELLHEAD_LIFT_LVL1,
            bahamut.journalMarker.knowYourEnemy.WELLHEAD_LIFT_LVL2,
            bahamut.journalMarker.knowYourEnemy.WELLHEAD_LIFT_LVL3,
        },
    },
    [3] = {},
}

quest.afterWarpDirector = 'AfterQuestWarpDirector'

-- processEvent_005_03 plays com0u510 and fades in only after a warp
-- (xivl-client-scripts:docs/quest-event-client-contracts.md, Com0u6.processEvent_005_03).
local function playBattleConclusion(player, activeQuest)
    -- Arg 1 until Ceruleum Shock or Appetite for Destruction is complete, applying the cutReplay 11180601 -213
    -- replay rule (xivl-client-scripts:docs/cutscene-replay-skip-contract.md) to the live scene.
    local hasMetCid = player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.CERULEUM_SHOCK) or
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_005_03', hasMetCid and 0 or 1)
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        quest:setCharVar(player, 'ScenePending', 0)
    end

    local area = player:getPrivateArea()
    local pos = player:getPos()
    quest:kickNoticeDirector(player)
    if area ~= nil and area.name == 'SimpleContentCom0u601' then
        getWorldManager():warpToPublicArea(player,
            bahamut.companyFieldPosts.knowYourEnemy.x, bahamut.companyFieldPosts.knowYourEnemy.y,
            bahamut.companyFieldPosts.knowYourEnemy.z, bahamut.companyFieldPosts.knowYourEnemy.rot)
    elseif area ~= nil then
        getWorldManager():warpToPrivateArea(player, area.name, area.type, pos[0], pos[1], pos[2], pos[3])
    else
        getWorldManager():warpToPublicArea(player, pos[0], pos[1], pos[2], pos[3])
    end
end

-- The won duel plays its scene from this notice inside the instance; a dropped notice replays later.
quest.onNotice = function(player, activeQuest, target)
    dismissNowLoadingVeil(player, activeQuest)
    if quest:getCharVar(player, 'ScenePending') == 1 and bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        playBattleConclusion(player, activeQuest)
        return
    end

    player:endEvent()
end

quest.onEventStarted = quest:eventStartedWhileValid()

quest.getJournalInformation = function(player)
    return { 0, 0, 0, 0, 0 }
end

local function warpToPublicLanding(player)
    local pos = player:getPos()
    getWorldManager():warpToPublicArea(player, pos[0], pos[1], pos[2], pos[3])
end

-- Client events: xivl-client-scripts:lua/registry.json (Com0u6).
-- processEventAUBREYStart returns showQuestInfomation's answer, and 1 accepts.
local function aubreyStartOnTrigger(player, npc, activeQuest)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest or getStaticActor('Com0u6'), 'processEventAUBREYStart')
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

local function aubreyHintOnTrigger(player, npc)
    callClientFunction(player, 'delegateEvent', player, getStaticActor('Com0u6'), 'processEvent_hint')
    player:endEvent()
    return true
end

-- ElevatorStandard.elevatorQuestAskEvent (xivl-client-scripts:lua/registry.json, ElevatorStandard methods).
-- It takes the held quest and answers 1 to ride. nq1F and nq2F ride the lift and fade in after
-- the warp, so they stage the notice; nq3F is empty
-- (xivl-client-scripts:data/quest_contracts.json, Com0u6 processEvent_elevator_nq1F/nq2F/nq3F).
local function newWellheadLiftOnTrigger(scene, noticeOptions)
    return function(player, npc, activeQuest)
        -- False hands the event back to the lift, so a decline keeps its floor menu.
        if player:isDead() or player:getPrivateArea() ~= nil then
            return false
        end

        local prog = quest:getProg(player)
        local answer = callClientFunction(player, 'elevatorQuestAskEvent', activeQuest)
        if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, prog) then
            return false
        end

        callClientFunction(player, 'delegateEvent', player, activeQuest, scene)
        player:endEvent()
        -- A nil answer reads as unrouted, so the ridden lift answers true to skip its menu.
        if not bahamut.quest.isSameRun(quest, player, activeQuest, prog) then
            -- A stale nq1F/nq2F ride still needs a warp to end its fade: the lift's own public landing floor.
            if noticeOptions ~= nil then
                getWorldManager():changeZone(player, nil, 0, 15,
                    landingArrival.x, landingArrival.y, landingArrival.z, landingArrival.rot, bahamut.zone.ULDAH_209)
            end

            return true
        end

        if noticeOptions ~= nil then
            quest:kickNoticeDirector(player, noticeOptions)
        end

        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', landingPrivateAreaType, 15,
            landingArrival.x, landingArrival.y, landingArrival.z, landingArrival.rot, bahamut.zone.ULDAH_209)
        return true
    end
end

-- The briefing leaves the liftless landing instance where the player stands.
local function ebolaffOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_005')
    player:endEvent()
    local advanced = quest:advanceFresh(player, activeQuest, 10, 20, 1, 'ebolaff:briefed')
    if (advanced or not player:hasQuest(quest.questId)) and player:getPrivateArea() ~= nil then
        warpToPublicLanding(player)
    end
end

-- Calibration, not retail: the retail refusal text is unidentified.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

local function fieldOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), bahamut.companyFieldPosts.knowYourEnemy, 14, 6) then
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

    -- Field entry uses the inherited ScenarioBaseClass join prompt.
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 20) then
        return
    end

    quest:enterContent(player, 'field', bahamut.companyFieldPosts.knowYourEnemy, entrants)
end

-- processEvent_010 arg 1 follows Appetite for Destruction (the Ala Mhigo branch), 2
-- Ceruleum Shock (the Silvertear branch), and 3 both, by the branch text.
local function cidOnTrigger(player, npc, activeQuest)
    -- A dropped victory notice replays its scene first; that scene ends in a warp, so Cid waits.
    if quest:getCharVar(player, 'ScenePending') == 1 then
        playBattleConclusion(player, activeQuest)
        return
    end

    local history = (player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION) and 1 or 0) +
        (player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.CERULEUM_SHOCK) and 2 or 0)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_010', history)
    -- A refused settlement aborts the rest of the batch, so the event ends first.
    player:endEvent()
    local settled = quest:advanceFresh(player, activeQuest, 30, 40, 3, 'completion:event', true)
    -- The settled talk also leaves the landing instance in place.
    if (settled or not player:hasQuest(quest.questId)) and player:getPrivateArea() ~= nil then
        warpToPublicLanding(player)
    end
end

-- Retail arbitration between Aubrey's offers is unknown. The orders outrank It Kills
-- with Fire's default-tier offer and the hint yields to it, so neither ties.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,
        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = aubreyStartOnTrigger },
        },
    },
    {
        priority = bahamut.questPriority.FALLBACK,
        check = function(player)
            return hasEarnedOrders(player) and not hasAttendedSpeeches(player)
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = { onTrigger = aubreyHintOnTrigger } },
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
            return prog == 10 or prog == 30
        end,
        -- A re-zone into the same zone id must not name it in the notice options.
        [bahamut.zone.ULDAH] =
        {
            ['Wellhead_Lift_Lvl1'] = { onTrigger = newWellheadLiftOnTrigger('processEvent_elevator_nq1F', { zoneId = bahamut.zone.ULDAH_209 }) },
        },
        [bahamut.zone.ULDAH_209] =
        {
            ['Wellhead_Lift_Lvl2'] = { onTrigger = newWellheadLiftOnTrigger('processEvent_elevator_nq2F', {}) },
            ['Wellhead_Lift_Lvl3'] = { onTrigger = newWellheadLiftOnTrigger('processEvent_elevator_nq3F') },
        },
    },
    {
        check = function(player, prog)
            return prog == 10
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = quest:progressEvent('processEvent_000') },
        -- Speakers follow an era transcript's labels for these text rows: _01 Jijina, _02
        -- Saelbmoht, _05 Stangyth, _06 Goodife, _07 Violenne.
        [bahamut.zone.ULDAH_209] =
        {
            ['Com0u6_Ebolaff'] = { onTrigger = ebolaffOnTrigger },
            ['Com0u6_Jijina'] = quest:progressEvent('processEvent_005_01'),
            ['Com0u6_Saelbmoht'] = quest:progressEvent('processEvent_005_02'),
            ['Com0u6_Stangyth'] = quest:progressEvent('processEvent_005_05'),
            ['Com0u6_Goodife'] = quest:progressEvent('processEvent_005_06'),
            ['Com0u6_Violenne'] = quest:progressEvent('processEvent_005_07'),
        },
    },
    {
        check = function(player, prog)
            return prog == 20
        end,
        [bahamut.zone.WESTERN_THANALAN] = { ['Com0u6_Battle_Entry'] = { onPush = fieldOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 30
        end,
        [bahamut.zone.ULDAH_209] =
        {
            ['Com0u6_Cid_Landing'] = { onTrigger = cidOnTrigger },
            ['Com0u6_Jijina'] = quest:progressEvent('processEvent_010_01'),
            ['Com0u6_Saelbmoht'] = quest:progressEvent('processEvent_010_02'),
            ['Com0u6_Ebolaff'] = quest:progressEvent('processEvent_010_03'),
            ['Com0u6_Stangyth'] = quest:progressEvent('processEvent_010_05'),
            ['Com0u6_Goodife'] = quest:progressEvent('processEvent_010_06'),
            ['Com0u6_Violenne'] = quest:progressEvent('processEvent_010_07'),
        },
    },
}

return quest
