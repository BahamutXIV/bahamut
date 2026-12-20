-----------------------------------
-- Quest: An Officer and a Wise Man
-- Quest ID: 111405
-- Quest Actor: Com0l5
-- Wiki: https://bahamut.miraheze.org/wiki/An_Officer_and_a_Wise_Man
-- Seq 0: accept Guincum's orders
-- Seq 10: enter the field duty at the Eastern La Noscea tunnel and defeat four unruly raiders
-- Seq 20: speak with Merlwyb and Urianger in the clearing instance
-- Seq 30: ride Zanthael's lift to the ceremony on the Bridge
-- Seq 40: speak with Y'shtola on the Bridge
-- Seq 45: Y'shtola heard, the return to the Mizzenmast pays the reward
-- Seq 50: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN, 'Quest/SimpleQuestBattle/QuestDirectorCom0l501')

quest.flags = { MerlwybTalkDone = 3, UriangerTalkDone = 4, ExitWarped = 5 }

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (111405).
    -- xivl-client-data:docs/grand-company-reward-rows.md (quest_new_reward row 111405).
    -- The reward window and log award 300 Storm Seals and no item (Qx_ulIIe0fc 11:08-11:10,
    -- Rh8A4LBYxls 14:03, wrGh7292CAo 26:19, EcZv51kLEUw 14:54, T_8Y5RaN0e0 12:02-12:04).
    ['completion:event'] = { exp = 1891, seal_company = bahamut.grandCompany.MAELSTROM, seal_amount = 300 },
}

local function hasEarnedOrders(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.ENGINEERING_VICTORY) and
        -- Calibration, not retail: a member of another company is not offered the Maelstrom's orders.
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.MAELSTROM)
end

-- Calibration, not retail: quest 111405 names no prerequisite in client data. The other companies'
-- fourth quests follow an era-wiki lead (Mirke Menagerie), not evidence.
local function hasServedAsRecruit(player)
    return player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.ARMS_RACE)
end

quest.canAcceptQuest = function(player)
    return hasEarnedOrders(player) and hasServedAsRecruit(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 50
end

quest.contentAreas =
{
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0l501',
        content = 'SimpleContentCom0l501',
        contentZoneId = bahamut.zone.EASTERN_LA_NOSCEA,
        from = 'currentArea',
        -- The journal says 'Up to two party members may accompany you.'
        -- (xivl-client-data:docs/grand-company-dialogue-variants.md, Journal item parameter branches; wrGh7292CAo 12:21).
        maxPartySize = 3,
    },
}

local pastArea = 'PrivateAreaMasterPast'
-- A server copy, no tracked evidence names the retail Bridge instance.
local bridgeType = 1
-- Inside the tunnel looking out the east mouth (Qx_ulIIe0fc 4:56, EcZv51kLEUw 6:29, wrGh7292CAo
-- 16:51), outside the trigger's push circle.
local clearingReturn = { x = 656.000, y = 50.466, z = -606.000, rot = 1.571 }
-- The hall centre facing the dais (Qx_ulIIe0fc 9:16, EcZv51kLEUw 11:44).
local bridgeLanding = { x = -320.000, y = 0.000, z = -320.000, rot = 3.142 }
-- Ahead of Zanthael facing the lift (Rh8A4LBYxls 14:01-14:08, wrGh7292CAo 26:18-26:21).
local mizzenmastLanding = { x = -442.830, y = 21.000, z = 177.820, rot = 2.792 }

local function merlwybPending(player, prog, activeQuest)
    return not quest:getFlag(activeQuest or player, 'MerlwybTalkDone')
end

local function uriangerPending(player, prog, activeQuest)
    return not quest:getFlag(activeQuest or player, 'UriangerTalkDone')
end

-- Journal phases 0..3 show xtx_journalxtxSea rows 284..287 at Prog 10..40
-- (xivl-client-data:docs/grand-company-dialogue-variants.md, Journal item parameter branches).
-- The trigger push circle is the class's shared radius 6 (calibration, not retail).
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            -- The minimap draws the post as a round white '!' (Rh8A4LBYxls 2:55, Qx_ulIIe0fc 1:39, EcZv51kLEUw 1:47).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0l5_Battle_Entry' },
            -- Retail clears Guincum's '!' on accept (Rh8A4LBYxls 1:51, Qx_ulIIe0fc 0:51).
            bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
        },
        markers = { bahamut.journalMarker.anOfficerAndAWiseMan.BATTLE_ENTRY },
    },
    [1] =
    {
        enpcs =
        {
            -- Re-armed so a player outside the clearing instance can return to it.
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,           push = true,                 uniqueId = 'Com0l5_Battle_Entry' },
            -- Retail shows a white talk '!' on both, and each clears after its own talk
            -- (wrGh7292CAo 14:01; Qx_ulIIe0fc 4:53, EcZv51kLEUw 4:53, T_8Y5RaN0e0 2:54, Rh8A4LBYxls 5:28).
            { enpc = bahamut.enpcClass.MERLWYB,           icon = bahamut.questIcon.MAP,  when = merlwybPending,  uniqueId = 'Com0l5_Merlwyb' },
            { enpc = bahamut.enpcClass.URIANGER_1060009,  icon = bahamut.questIcon.MAP,  when = uriangerPending, uniqueId = 'Com0l5_Urianger' },
        },
        -- The map marker clearing per talk is not observed.
        markers =
        {
            { marker = bahamut.journalMarker.anOfficerAndAWiseMan.MERLWYB,  when = merlwybPending },
            { marker = bahamut.journalMarker.anOfficerAndAWiseMan.URIANGER, when = uriangerPending },
        },
    },
    [2] =
    {
        -- Retail shows Zanthael's talk '!' (Qx_ulIIe0fc 5:17, wrGh7292CAo 20:14, EcZv51kLEUw 6:53, Rh8A4LBYxls 7:38).
        -- The walk-in trigger is disarmed (wrGh7292CAo 16:56 reaches the post with no prompt).
        enpcs = { { enpc = bahamut.enpcClass.ZANTHAEL, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.anOfficerAndAWiseMan.ZANTHAEL },
    },
    [3] =
    {
        enpcs =
        {
            -- Retail draws a blue orb '!' on Y'shtola that stays after her talk (Rh8A4LBYxls 11:30, 13:53;
            -- Qx_ulIIe0fc 10:56, EcZv51kLEUw 14:38). The Bridge bystanders carry no icon (Qx_ulIIe0fc 9:17).
            { enpc = bahamut.enpcClass.YSHTOLA, icon = bahamut.questIcon.PLATE, uniqueId = 'Com0l5_Yshtola_Bridge' },
            bahamut.enpcClass.ZANTHAEL,
        },
        markers = { bahamut.journalMarker.anOfficerAndAWiseMan.YSHTOLA },
    },
    -- Rh8A4LBYxls 14:08 still shows a '!' on Zanthael after completion. Its source is unidentified and not modelled.
    [4] = {},
}

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onEventStarted = quest:eventStartedAtProg(10)

local function isOnBridge(player)
    local area = player:getPrivateArea()
    return player:getZoneId() == bahamut.zone.SAILORS_WARD and area ~= nil and
        area.name == pastArea and area.type == bridgeType
end

local function rideToMizzenmast(player)
    getWorldManager():changeZone(player, nil, 0, 15,
        mizzenmastLanding.x, mizzenmastLanding.y, mizzenmastLanding.z, mizzenmastLanding.rot, bahamut.zone.LIMSA_LOMINSA)
end

-- Client events: xivl-client-scripts:lua/registry.json (Com0l5); accept answer 1
-- (xivl-client-scripts:data/quest_contracts.json, Com0l5 processEventGUINCUMStart).
local function guincumStartOnTrigger(player, npc, activeQuest)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest or getStaticActor('Com0l5'), 'processEventGUINCUMStart')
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

-- No capture shows the hint, so it draws no '!' on Guincum.
local function guincumHintOnTrigger(player, npc)
    callClientFunction(player, 'delegateEvent', player, getStaticActor('Com0l5'), 'processEvent_hint')
    player:endEvent()
    return true
end

-- Calibration, not retail: the retail text for an unready member is unidentified.
local memberNotReadyText = 'A party member is not ready to enter this duty.'

-- Retail asks 'Duty calls. Do you wish to proceed with ...' (worldMaster row 25015; Rh8A4LBYxls 2:59,
-- Qx_ulIIe0fc 1:39, wrGh7292CAo 12:18, EcZv51kLEUw 1:53) and refuses a large party only after the Yes
-- (wrGh7292CAo 12:17-12:21).
local function fieldOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), bahamut.officerClearing.post, 14, 6) then
        player:endEvent()
        return
    end

    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    local entrants, refusal = quest:getContentEntrants(player, 'field')
    if entrants == nil then
        if refusal == 'partyTooLarge' then
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.CONTENT_MEMBER_LIMIT, bahamut.messageType.SYSTEM,
                quest.contentAreas.field.maxPartySize)
        else
            player:sendMessage(bahamut.messageType.SYSTEM, '', memberNotReadyText)
        end

        return
    end

    quest:enterContent(player, 'field', bahamut.officerClearing.post, entrants)
end

-- Calibration, not retail: a player outside the clearing before both talks is asked back in.
local function clearingReturnOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), bahamut.officerClearing.post, 14, 6) then
        player:endEvent()
        return
    end

    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'instanceAreaJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 20) then
        return
    end

    getWorldManager():warpToPrivateArea(player, pastArea, bahamut.officerClearing.privateAreaType,
        bahamut.officerClearing.landing.x, bahamut.officerClearing.landing.y, bahamut.officerClearing.landing.z, bahamut.officerClearing.landing.rot)
end

-- Plain talks in either order (Rh8A4LBYxls 3:48 Urianger first, Qx_ulIIe0fc Merlwyb first). _01 answers a
-- repeat talk (Rh8A4LBYxls 5:32). The second distinct talk loads straight back to the tunnel with no hold
-- (Rh8A4LBYxls 7:36, Qx_ulIIe0fc 4:55, EcZv51kLEUw 6:26, wrGh7292CAo 16:49).
-- The journal line rides before the load, not after it.
local function newClearingOnTrigger(flag, event)
    return function(player, npc, activeQuest)
        local talked = quest:getFlag(player, flag)
        callClientFunction(player, 'delegateEvent', player, activeQuest, talked and event .. '_01' or event)
        player:endEvent()
        if not bahamut.quest.isSameRun(quest, player, activeQuest, 20) then
            return
        end

        if not talked then
            quest:setFlag(player, flag, true)
        end

        if not (quest:getFlag(player, 'MerlwybTalkDone') and quest:getFlag(player, 'UriangerTalkDone')) then
            bahamut.quest.refreshENpcs(player:getQuest(quest.questId))
            return
        end

        if quest:advanceFresh(player, activeQuest, 20, 30, 2, 'clearing:reported') and player:getPrivateArea() ~= nil then
            getWorldManager():warpToPublicArea(player, clearingReturn.x, clearingReturn.y, clearingReturn.z, clearingReturn.rot)
        end
    end
end

-- nq1 asks 'Access the lift?' (row 79) and on 1 plays elv0l110 then com0l610, and nq2 elv0l110 alone; both
-- fade in only after a warp (xivl-client-scripts:docs/quest-event-client-contracts.md, Com0l5). Retail loads
-- onto the Bridge after both scenes (Qx_ulIIe0fc 5:45-9:16, EcZv51kLEUw 7:22-11:41), so the warp follows the
-- delegate. Journal phase 3 prints at the ask, about 3 minutes before retail's Bridge arrival. nq2 re-rides
-- at Prog 40 and 45 with no transition, as row 287 sends the player back to Y'shtola.
local function zanthaelOnTrigger(player, npc, activeQuest)
    -- A wallet that cannot take the seals is refused at the lift, since the Bridge has no other way
    -- out than Y'shtola's talk.
    if quest:getCharVar(player, 'Milestone:completion:event') == 0 and
        bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return true
    end

    local prog = quest:getProg(player)
    local firstRide = prog == 30
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest,
        firstRide and 'processEvent_elevator_nq1' or 'processEvent_elevator_nq2')
    player:endEvent()
    -- The client already spoke its decline line.
    if answer ~= 1 then
        return true
    end

    local admitted
    if firstRide then
        admitted = quest:advanceFresh(player, activeQuest, 30, 40, 3, 'ceremony:attended')
    else
        admitted = bahamut.quest.isSameRun(quest, player, activeQuest, prog)
    end

    -- A faded scene still needs a warp to end its fade.
    if not admitted then
        rideToMizzenmast(player)
        return true
    end

    quest:kickNoticeDirector(player, { zoneId = bahamut.zone.SAILORS_WARD })
    getWorldManager():changeZone(player, pastArea, bridgeType, 15,
        bridgeLanding.x, bridgeLanding.y, bridgeLanding.z, bridgeLanding.rot, bahamut.zone.SAILORS_WARD)
    return true
end

-- The exit re-checks the run and the area once the talk closes. A replaced or removed run still leaves
-- the Bridge, unpaid. The kick goes last before the warp so the landing notice settles.
local function leaveBridge(player, activeQuest, prog)
    if not isOnBridge(player) then
        return
    end

    local exiting = false
    if player:getQuest(quest.questId) ~= nil then
        -- No journal, reward or icon change follows her talk in any run, so Prog 45 stays in phase 3.
        if prog == 40 then
            exiting = quest:advanceFresh(player, activeQuest, 40, 45, 3, 'yshtola:heard')
        else
            exiting = bahamut.quest.isSameRun(quest, player, activeQuest, 45)
        end
    end

    if exiting then
        quest:setFlag(activeQuest, 'ExitWarped', true)
        quest:kickNoticeDirector(player, { zoneId = bahamut.zone.LIMSA_LOMINSA })
    end

    rideToMizzenmast(player)
end

-- Numeric 1 selects row 59, any other value rows 64, 69 and 70
-- (xivl-decomp:docs/event/grand-company-mission-bytecode.md, Level-25 fifth-quest predicates).
-- 1 for a player who finished the other two companies' fifth quests, by the matching branches of Com0u5 and
-- Com0g5. Consistent with the one testable run (wrGh7292CAo 25:43-25:54 with Burning Man still offered at
-- 28:10-28:20). Retail loads 6 s after the talk closes in four runs and 8 s in one, with no prompt
-- (Qx_ulIIe0fc 10:52-10:58, EcZv51kLEUw 14:39-14:45, wrGh7292CAo 26:05-26:11, T_8Y5RaN0e0 11:45-11:51,
-- Rh8A4LBYxls 13:47-13:55). The exit follows the talk with no hold.
-- A Prog 45 re-talk replays the scene and exits again.
local function yshtolaOnTrigger(player, npc, activeQuest)
    -- A paid milestone only retries completion. Otherwise refuse before the talk
    -- shows a seal total the wallet cannot take.
    local unpaid = quest:getCharVar(player, 'Milestone:completion:event') == 0
    if unpaid and bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    local servedAll = player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.BURNING_MAN)
    local prog = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_015', servedAll and 1 or 0)
    player:endEvent()
    leaveBridge(player, activeQuest, prog)
end

-- Retail shows the reward window 0.5-3 s after the Mizzenmast load, never on the Bridge (Rh8A4LBYxls 14:03,
-- EcZv51kLEUw 14:54). EXP, 1, then slot selectors follows the retail War0j1 sqrwa
-- (xivl-decomp:docs/script/job-action-grants.md). Calibration: selector 5 naming the seal block
-- (row 111405 columns 55 and 57, xivl-client-data:docs/grand-company-reward-rows.md) is not yet in tracked evidence.
local function settleOnLanding(player, activeQuest)
    local unpaid = quest:getCharVar(player, 'Milestone:completion:event') == 0
    if unpaid then
        if bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
            player:endEvent()
            return
        end

        if bahamut.quest.isSameRun(quest, player, activeQuest, 45) then
            callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 5)
        end
    end

    -- A refused settlement aborts the rest of the batch, so the event ends first.
    player:endEvent()
    quest:advanceFresh(player, activeQuest, 45, 50, 4, 'completion:event', true)
end

-- One notice serves the nq1 and nq2 Bridge arrivals and the Mizzenmast landing.
quest.onNotice = function(player, activeQuest, target)
    dismissNowLoadingVeil(player, activeQuest)
    -- The veil lift can park the coroutine, so resolve the quest again.
    activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    local prog = quest:getProg(player)
    -- Retail logs 'You have entered an instance.' on the Bridge arrival (EcZv51kLEUw 11:44, Qx_ulIIe0fc 9:16).
    -- The engine appends it to every transfer into a private area, so the notice sends none.

    -- Only the exit's own landing settles; an nq2 arrival at Prog 45 lands on the Bridge unpaid.
    if quest:getFlag(activeQuest, 'ExitWarped') then
        quest:setFlag(activeQuest, 'ExitWarped', false)
        if prog == 45 and player:getZoneId() == bahamut.zone.LIMSA_LOMINSA and player:getPrivateArea() == nil then
            settleOnLanding(player, activeQuest)
            return
        end
    end

    player:endEvent()
end

-- Speakers match the nameplates (EcZv51kLEUw 12:08-12:29, Qx_ulIIe0fc 9:17-10:56). 015_01 declares a fourth
-- parameter it never reads (xivl-client-scripts:docs/quest-event-client-contracts.md, Com0l5 talk methods
-- and text rows), so no argument follows.
local bridgeBystanders =
{
    ['Com0l5_Yshtola_Bridge'] = { onTrigger = yshtolaOnTrigger },
    ['Com0l5_Tattooed_Pirate'] = quest:progressEvent('processEvent_015_01'),
    ['Com0l5_Hot_Headed_Pirate'] = quest:progressEvent('processEvent_015_02'),
    ['Com0l5_Slaiboli'] = quest:progressEvent('processEvent_015_03'),
    ['Com0l5_Syhrdaeg'] = quest:progressEvent('processEvent_015_04'),
}

-- Retail arbitration between Guincum's offers is unknown. The orders outrank It Kills with Fire's default-tier
-- offer and the hint yields to it, so neither ties. Retail draws a white '!' on Guincum (Rh8A4LBYxls 0:10,
-- Qx_ulIIe0fc 0:10, wrGh7292CAo 2:01, EcZv51kLEUw 0:14).
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,
        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = guincumStartOnTrigger },
        },
    },
    {
        priority = bahamut.questPriority.FALLBACK,
        check = function(player)
            return hasEarnedOrders(player) and not hasServedAsRecruit(player)
        end,
        [bahamut.zone.MAELSTROM_COMMAND] = { ['Storm_Guincum'] = { onTrigger = guincumHintOnTrigger } },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,
        [bahamut.zone.MAELSTROM_COMMAND] = { ['Storm_Guincum'] = { onTrigger = guincumStartOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 10
        end,
        [bahamut.zone.MAELSTROM_COMMAND] = { ['Storm_Guincum'] = quest:progressEvent('processEvent_000') },
        [bahamut.zone.EASTERN_LA_NOSCEA] = { ['Com0l5_Battle_Entry'] = { onPush = fieldOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 20
        end,
        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Com0l5_Battle_Entry'] = { onPush = clearingReturnOnPush },
            ['Com0l5_Merlwyb'] = { onTrigger = newClearingOnTrigger('MerlwybTalkDone', 'processEvent_005_merlwyb') },
            ['Com0l5_Urianger'] = { onTrigger = newClearingOnTrigger('UriangerTalkDone', 'processEvent_005_uri') },
        },
    },
    {
        check = function(player, prog)
            return prog == 30 or prog == 40 or prog == 45
        end,
        [bahamut.zone.LIMSA_LOMINSA] = { ['Zanthael'] = { onTrigger = zanthaelOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 40 or prog == 45
        end,
        [bahamut.zone.SAILORS_WARD] = bridgeBystanders,
    },
}

return quest
