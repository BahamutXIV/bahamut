-----------------------------------
-- Quest: Engineering Victory
-- Quest ID: 111404
-- Quest Actor: Com0l4
-- Wiki: https://bahamut.miraheze.org/wiki/Engineering_Victory
-- Seq 0: accept Guincum's orders
-- Seq 10: enter the field duty at the Eastern La Noscea canyon and defeat three imperial waves
-- Seq 20: report the magitek transceiver to Guincum, who returns it to the player
-- Seq 30: deliver the transceiver to Ebrelnaux in the Millers' Glade instance
-- Seq 40: return to Guincum
-- Seq 50: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.maelstrom.ENGINEERING_VICTORY, 'Quest/SimpleQuestBattle/QuestDirectorCom0l401')

quest.flags = { NymieneTalkDone = 0, AergflohTalkDone = 1 }

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (111404).
    -- xivl-client-data:docs/grand-company-reward-rows.md (quest_new_reward row 111404).
    -- The reward window shows 1,541 experience points and 500 Storm Seals (BgDBvne06_s 11:28, f2fn4Qff5os 13:48).
    ['completion:event'] = { exp = 1541, seal_company = bahamut.grandCompany.MAELSTROM, seal_amount = 500 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.SEALS_FOR_THE_WHORL) and
        -- Calibration, not retail: a member of another company is not offered the Maelstrom's orders.
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.MAELSTROM)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 50
end

quest.contentAreas =
{
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0l401',
        content = 'SimpleContentCom0l401',
        contentZoneId = bahamut.zone.EASTERN_LA_NOSCEA,
        from = 'currentArea',
        -- The journal says 'Up to two party members may accompany you.'
        -- (xivl-client-data:manifests/tables.json xtx_journalxtxSea.csv row 235, ku0GMNMwvhs 1:58).
        maxPartySize = 3,
    },
}

-- The Millers' Glade entry, at xivl-client-data:docs/quest-marker-rows.md (row 11150304).
-- y is the zone 145 collision floor.
local gladePost = { x = 1350.380, y = 221.919, z = 1351.410, rot = 0.000 }
-- A server copy, no tracked evidence names the retail glade instance.
local gladeType = 1

-- Journal phases 0..3 show xtx_journalxtxSea rows 235..238 at Prog 10..40
-- (xivl-client-data:docs/grand-company-dialogue-variants.md, Journal item parameter branches).
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            -- The push circle is the class's shared radius 6 (calibration, not retail).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0l4_Battle_Entry' },
            bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
        },
        markers = { bahamut.journalMarker.engineeringVictory.BATTLE_ENTRY },
    },
    [1] =
    {
        -- Retail shows Guincum's talk '!' after the duty (bT5iqBUgjuI 8:04, ku0GMNMwvhs 4:49).
        enpcs = { { enpc = bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.engineeringVictory.GUINCUM },
    },
    [2] =
    {
        enpcs =
        {
            -- Disarmed after delivery, when the map drops the glade pin (f2fn4Qff5os 10:46-10:55).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0l4_Glade_Entry' },
            -- Retail shows Ebrelnaux's talk '!' and no icon on Nymiene or Aergfloh (BgDBvne06_s 7:30).
            { enpc = bahamut.enpcClass.EBRELNAUX,         icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.NYMIENE,
            bahamut.enpcClass.AERGFLOH,
            -- The retail '!' on Guincum here (ku0GMNMwvhs 6:45) cannot be told apart from his other offers.
            bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM,
        },
        -- The map names the glade entry '???', not Ebrelnaux (bT5iqBUgjuI 9:19).
        markers = { bahamut.journalMarker.engineeringVictory.GLADE_ENTRY },
    },
    [3] =
    {
        -- Retail draws a blue orb '!' on Guincum here (ku0GMNMwvhs 10:32, f2fn4Qff5os 12:12, BgDBvne06_s 10:06).
        enpcs = { { enpc = bahamut.enpcClass.STORM_LIEUTENANT_GUINCUM, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.engineeringVictory.GUINCUM },
    },
    [4] = {},
}

quest.onEventStarted = quest:eventStartedAtProg(10)

-- Parameter 2 lists the magitek transceiver under Quest Items while it is held (bT5iqBUgjuI 6:55,
-- f2fn4Qff5os 10:46). xivl-client-data:docs/grand-company-dialogue-variants.md (Journal item parameter branches).
quest.getJournalInformation = function(player)
    return bahamut.questItems.has(player, bahamut.item.MAGITEK_TRANSCEIVER) and 1 or 0
end

local function removeTransceiver(player)
    if bahamut.questItems.has(player, bahamut.item.MAGITEK_TRANSCEIVER) then
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(bahamut.item.MAGITEK_TRANSCEIVER, 1)
    end
end

-- Event names and accept answer: xivl-client-scripts:lua/registry.json (Com0l4),
-- xivl-client-scripts:docs/job-grand-company-event-contracts.md (Com0l4 Start).
local function guincumStartOnTrigger(player, npc, activeQuest)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest or getStaticActor('Com0l4'), 'processEventGUINCUMStart')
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

    quest:advanceOwned(player, activeQuest, 0, 10, 0, 'orders:accepted')
    return true
end

-- Calibration, not retail: the retail text for an unready member is unidentified.
local memberNotReadyText = 'A party member is not ready to enter this duty.'

-- Retail runs the duty in the open field with no load. The private content area is a server choice.
local function fieldOnPush(player, npc, activeQuest)
    local pos = player:getPos()
    if player:isDead() or player:getPrivateArea() ~= nil or
        (pos[0] - bahamut.companyFieldPosts.engineeringVictory.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.engineeringVictory.z) ^ 2 > 14 ^ 2 then
        player:endEvent()
        return
    end

    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'field')
    if entrants == nil then
        if refusal == 'partyTooLarge' then
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.CONTENT_MEMBER_LIMIT, bahamut.messageType.SYSTEM,
                quest.contentAreas.field.maxPartySize)
        else
            player:sendMessage(bahamut.messageType.SYSTEM, '', memberNotReadyText)
        end

        player:endEvent()
        return
    end

    -- Retail asks 'Duty calls. Do you wish to proceed with ...' (worldMaster row 25015,
    -- ku0GMNMwvhs 2:50, BgDBvne06_s 2:57).
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    quest:enterContent(player, 'field', bahamut.companyFieldPosts.engineeringVictory, entrants)
end

-- The post sits on the Eastern/Upper La Noscea seam (sql/seamless_zone_change_bounds.sql row 6): a player
-- from Upper La Noscea pushes before the crossing flips their zone id, so both zone keys answer.
local battleEntryPush = { ['Com0l4_Battle_Entry'] = { onPush = fieldOnPush } }

-- Prog 20 is the victory receipt, so a lost or refused transceiver is re-granted here (server policy).
-- Retail keeps the transceiver through the report (bT5iqBUgjuI 9:19 Quest Items).
local function guincumReportOnTrigger(player, npc, activeQuest)
    if not bahamut.questItems.giveKeyItem(player, bahamut.item.MAGITEK_TRANSCEIVER) then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_010')
    player:endEvent()
    quest:advanceOwned(player, activeQuest, 20, 30, 2, 'transceiver:reported')
end

local function guincumReminderOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_010_1')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        bahamut.questItems.giveKeyItem(player, bahamut.item.MAGITEK_TRANSCEIVER)
    end
end

-- Retail asks 'Enter this instance?' (worldMaster 34112, ku0GMNMwvhs 7:24, f2fn4Qff5os 9:49,
-- BgDBvne06_s 7:21) and reloads on the same spot (f2fn4Qff5os 9:58).
local function gladeEntryOnPush(player, npc, activeQuest)
    local pos = player:getPos()
    if player:isDead() or player:getPrivateArea() ~= nil or
        (pos[0] - gladePost.x) ^ 2 + (pos[2] - gladePost.z) ^ 2 > 14 ^ 2 or
        quest:getProg(player) ~= 30 then
        player:endEvent()
        return
    end

    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'instanceAreaJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return
    end

    -- Each visit opens with the first-talk lines again.
    quest:setFlag(player, 'NymieneTalkDone', false)
    quest:setFlag(player, 'AergflohTalkDone', false)
    pos = player:getPos()
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', gladeType, pos[0], pos[1], pos[2], pos[3])
end

-- Retail logs only the journal line and loads back to the same spot (f2fn4Qff5os 10:33-10:36,
-- BgDBvne06_s 9:49-9:52). The journal line rides before the load, not after it.
local function ebrelnauxOnTrigger(player, npc, activeQuest)
    -- The completed battle still proves the transceiver if it was lost in transit.
    if not bahamut.questItems.giveKeyItem(player, bahamut.item.MAGITEK_TRANSCEIVER) then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_015')
    player:endEvent()
    if not quest:advanceOwned(player, activeQuest, 30, 40, 3, 'transceiver:delivered') then
        return
    end

    -- Saving the delivery first leaves a recoverable receipt across a disconnect.
    removeTransceiver(player)
    if player:getPrivateArea() ~= nil then
        local pos = player:getPos()
        getWorldManager():warpToPublicArea(player, pos[0], pos[1], pos[2], pos[3])
    end
end

-- Numeric 1 selects row 44, any other value row 45
-- (xivl-decomp:docs/event/grand-company-mission-bytecode.md, Nymiene and Aergfloh talks).
-- 1 for a player who met Nymiene in Quid Pro Quo, and _01 for a repeat talk in a visit.
local function nymieneOnTrigger(player, npc, activeQuest)
    local talked = quest:getFlag(player, 'NymieneTalkDone')
    if talked then
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventNymiene_01')
    else
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventNymiene',
            player:hasCompletedQuest(bahamut.quest.side.QUID_PRO_QUO) and 1 or 0)
    end

    player:endEvent()
    if not talked and bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        quest:setFlag(player, 'NymieneTalkDone', true)
    end
end

-- _01 answers a repeat talk in a visit.
local function aergflohOnTrigger(player, npc, activeQuest)
    local talked = quest:getFlag(player, 'AergflohTalkDone')
    callClientFunction(player, 'delegateEvent', player, activeQuest, talked and 'processEventAergfloh_01' or 'processEventAergfloh')
    player:endEvent()
    if not talked and bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        quest:setFlag(player, 'AergflohTalkDone', true)
    end
end

-- Numeric 1 selects the dialogue, any other value the com0l410 scene
-- (xivl-decomp:docs/event/grand-company-mission-bytecode.md, Level-22 finale predicates).
-- The scene plays once per character, at the first company's fourth quest (x0Ws90msjRU
-- 13:39). The retail producer is unidentified.
local function getSharedFinaleSeen(player)
    return (player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH) or
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.ARMS_RACE)) and 1 or 0
end

local function guincumClearOnTrigger(player, npc, activeQuest)
    -- A paid milestone only retries completion. Otherwise refuse before the talk
    -- shows a seal total the wallet cannot take.
    local unpaid = quest:getCharVar(player, 'Milestone:completion:event') == 0
    if unpaid and bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    -- A saved delivery may outlive the separate removal of the transceiver.
    removeTransceiver(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_020', getSharedFinaleSeen(player))
    -- Retail shows the reward window after the talk (BgDBvne06_s 11:28, f2fn4Qff5os 13:48). EXP, 1, then
    -- slot selectors follows the retail War0j1 sqrwa (xivl-decomp:docs/script/job-action-grants.md).
    -- Selector 5 naming the seal block (row 111404 columns 55 and 57,
    -- xivl-client-data:docs/grand-company-reward-rows.md) is not yet in tracked evidence.
    if unpaid and bahamut.quest.isSameRun(quest, player, activeQuest, 40) then
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 5)
    end

    -- A refused settlement aborts the rest of the batch, so the event ends first.
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 40) then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = 40, to = 50 },
            journal = { phase = 4 },
            cause = 'coroutineComplete',
            complete = true,
        }, activeQuest)
    -- A settled talk clears the report mark. A failed settlement keeps the quest and its mark.
    -- The deferred spawn pass then restores a follow-up offer's mark (BgDBvne06_s 11:34).
    if result == 'queued' or result == 'applied' or result == 'alreadyApplied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- Retail arbitration between Guincum's offers is unknown. The orders outrank It Kills
-- with Fire's default-tier offer, so the two offers never tie.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,
        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = guincumStartOnTrigger },
        },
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
        -- The only pre-duty repeat the client defines (xivl-client-scripts:lua/registry.json, Com0l4).
        [bahamut.zone.MAELSTROM_COMMAND] = { ['Storm_Guincum'] = quest:progressEvent('processEvent_000_1') },
        [bahamut.zone.EASTERN_LA_NOSCEA] = battleEntryPush,
        [bahamut.zone.UPPER_LA_NOSCEA] = battleEntryPush,
    },
    {
        check = function(player, prog)
            return prog == 20
        end,
        [bahamut.zone.MAELSTROM_COMMAND] = { ['Storm_Guincum'] = { onTrigger = guincumReportOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 30
        end,
        [bahamut.zone.MAELSTROM_COMMAND] = { ['Storm_Guincum'] = { onTrigger = guincumReminderOnTrigger } },
        [bahamut.zone.COERTHAS_EASTERN_LOWLANDS] =
        {
            ['Com0l4_Glade_Entry'] = { onPush = gladeEntryOnPush },
            ['Gc_1060011'] = { onTrigger = ebrelnauxOnTrigger },
            ['Com0l4_Nymiene'] = { onTrigger = nymieneOnTrigger },
            ['Com0l4_Aergfloh'] = { onTrigger = aergflohOnTrigger },
        },
    },
    {
        check = function(player, prog)
            return prog == 40
        end,
        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = guincumClearOnTrigger },
        },
    },
}

return quest
