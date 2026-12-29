-----------------------------------
-- Quest: Their Finest Hour
-- Quest ID: 111605
-- Quest Actor: Com0g5
-- Wiki: https://bahamut.miraheze.org/wiki/Their_Finest_Hour
-- Seq 0: accept Fulke's orders and the ceremony invitation
-- Seq 10: attend the ceremony at Mih Khetto's Amphitheatre
-- Seq 20: speak with Papalymo in the amphitheatre instance and receive Earthbreaker
-- Seq 30: defeat the clay golem's group at the Rootslake
-- Seq 40: speak with Urianger in the Rootslake instance
-- Seq 50: completed
-----------------------------------

require('globals/item')
require('globals/interaction/quest_items')

local quest = Quest:new(bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR, 'Quest/QuestDirectorCom0g501')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (111605).
    -- xivl-client-data:docs/grand-company-reward-rows.md (quest_new_reward row 111605).
    -- The log awards 'You are awarded 300 Serpent Seals.' (FuGXsBkM3IM 8:32, sCHYiUi-444 7:57).
    ['completion:event'] = { exp = 1891, seal_company = bahamut.grandCompany.TWIN_ADDER, seal_amount = 300 },
}

-- Gap: retail also requires the other companies' early quests and answers with
-- processEventFulkeHint otherwise; that gate is not implemented.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THE_MAIL_MUST_GET_THROUGH) and
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.TWIN_ADDER)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 50
end

quest.contentAreas =
{
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0g501',
        content = 'SimpleContentCom0g501',
        contentZoneId = bahamut.zone.SOUTH_SHROUD,
        from = 'currentArea',
        -- The journal says 'Up to two party members may accompany you.' (f8urd61bwpA 7:14).
        maxPartySize = 3,
    },
}

-- The ceremony trigger's post, at xivl-client-data:docs/quest-marker-rows.md (row 11160401).
local ceremonyPost = { x = -63.560, y = 18.130, z = -1565.320, rot = 0.000 }
local pastArea = 'PrivateAreaMasterPast'
-- Server copies, no tracked evidence names the retail instances.
local amphitheatreType = 13
local rootslakeType = 1
-- Retail lands in the bowl below Papalymo (f8urd61bwpA 5:49, sCHYiUi-444 3:40). Owner placement is a calibration.
local amphitheatreLanding = { x = -96.140, y = 11.100, z = -1628.285, rot = 1.068 }
-- Retail loads back to the public gate (f8urd61bwpA 7:06-7:08). The public gate stays shut, since
-- row 2317 binds no door group and its collision closes the bowl, so the return lands outside it.
-- The spot, on the bench path facing the gate, y on the zone 206 navmesh.
local gateReturn = { x = -86.980, y = 16.226, z = -1599.920, rot = -2.524 }

-- Progression and marker bindings reconstruct the campaign objectives. The trigger
-- push circles are the class's shared radius 6 (calibration, not retail).
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0g5_Ceremony' },
            -- Retail clears Fulke's '!' on accept (9QbPDADctoI 0:45, UiYUjKjN_WA 0:35).
            bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE,
        },
        markers = { bahamut.journalMarker.theirFinestHour.CEREMONY },
    },
    [1] =
    {
        enpcs =
        {
            -- Re-armed so a player outside the amphitheatre instance can return to it.
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,                     push = true, uniqueId = 'Com0g5_Ceremony' },
            -- Retail shows Papalymo's talk '!' in the instance (f8urd61bwpA 5:49, UiYUjKjN_WA 06:21).
            { enpc = bahamut.enpcClass.PAPALYMO_SCENE,    icon = bahamut.questIcon.MAP,  uniqueId = 'Com0g5_Papalymo_City' },
        },
        markers = { bahamut.journalMarker.theirFinestHour.PAPALYMO },
    },
    [2] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0g5_Battle_Entry' } },
        markers = { bahamut.journalMarker.theirFinestHour.BATTLE_ENTRY },
    },
    [3] =
    {
        enpcs =
        {
            -- The same post asks into the Rootslake instance (FuGXsBkM3IM 6:29, 9QbPDADctoI 10:47).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE,     talk = false,                      push = true, uniqueId = 'Com0g5_Battle_Entry' },
            -- Retail draws a blue orb '!' on Urianger and no icon on Papalymo (FuGXsBkM3IM 6:35).
            { enpc = bahamut.enpcClass.URIANGER_1060009,  icon = bahamut.questIcon.PLATE,    uniqueId = 'Com0g5_Urianger_Field' },
            { enpc = bahamut.enpcClass.PAPALYMO_SCENE,    uniqueId = 'Com0g5_Papalymo_Field' },
        },
        markers = { bahamut.journalMarker.theirFinestHour.URIANGER },
    },
    [4] = {},
}

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onNotice = function(player, activeQuest, target)
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()
end

quest.onEventStarted = quest:eventStartedWhileValid()

-- Quest item rows: xivl-client-data:docs/grand-company-dialogue-variants.md
-- (Journal item parameter branches). INFERRED: each value is 1 while the item is held.
quest.getJournalInformation = function(player)
    return bahamut.questItems.has(player, bahamut.item.CEREMONY_INVITATION) and 1 or 0,
        bahamut.questItems.has(player, bahamut.item.EARTHBREAKER) and 1 or 0
end

-- Clay golem client class 2208903 (xivl-captures:studies/gamerescape-tables/derived/mob-gap-brackets.csv row 50).
local clayGolemClass = 2208903
-- The use range and both magnitudes, flat ATK and DEF like Riot Blade's Defense Down.
local earthbreakerRange = 15
local earthbreakerMagnitude = 100
-- Both debuffs wear off about 30 s after each use (FuGXsBkM3IM 5:27-6:01).
local earthbreakerSeconds = 30

-- Retail lowers the clay golem's attack and defense, and any holder on the quest may
-- use it again during the duty (FuGXsBkM3IM 5:27-5:30, QlqPZF4cTa4 18:35).
-- Gap: the 'You use Earthbreaker on the clay golem.' row is unidentified, so no use line is sent.
-- Gap: the debuffs reach the client only as the status snapshot, so the log lacks retail's
-- '...attack power is decreased.', '...defense is decreased.' and their 'no longer decreased'
-- lines (FuGXsBkM3IM 5:27-5:30, 5:59-6:01).
-- Gap: a content mob resolves only in its owner's session, so a party member's use finds no target.
bahamut.itemUse.register(bahamut.item.EARTHBREAKER,
    function(player, itemReference, target)
        local area = player:getPrivateArea()
        if quest:getProg(player) ~= 30 or area == nil or area.name ~= quest.contentAreas.field.content or
            target == nil or not bahamut.questItems.has(player, bahamut.item.EARTHBREAKER) then
            return
        end

        local golem = player:getActorInInstance(target.actorId)
        if golem == nil or golem.actorClassId ~= clayGolemClass or golem:getHP() <= 0 then
            return
        end

        -- Retail answers an out-of-range use with 'The target is too far away.' (b0cOBp8V3PI).
        -- Row 32539 of the two identical rows.
        local from, to = player:getPos(), golem:getPos()
        if (from[0] - to[0]) ^ 2 + (from[2] - to[2]) ^ 2 > earthbreakerRange ^ 2 then
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M32_TARGET_TOO_FAR_AWAY_32539, bahamut.messageType.SYSTEM)
            return
        end

        golem:addStatusEffect(bahamut.statusEffect.ATTACK_DOWN, 1, earthbreakerMagnitude, earthbreakerSeconds, 0)
        golem:addStatusEffect(bahamut.statusEffect.DEFENSE_DOWN, 1, earthbreakerMagnitude, earthbreakerSeconds, 0)
    end)

local function removeKeyItem(player, itemId)
    if bahamut.questItems.has(player, itemId) then
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):removeItem(itemId, 1)
    end
end

-- Client events: xivl-client-scripts:lua/registry.json (Com0g5).
-- Gap: retail logs the invitation between 'accepted' and the journal line (f8urd61bwpA 0:31,
-- 9QbPDADctoI 0:44-0:45). addQuest prints both lines together, so the invitation follows them.
local function fulkeStartOnTrigger(player, npc, activeQuest)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest or getStaticActor('Com0g5'), 'processEventFulkeStart')
    player:endEvent()
    if answer ~= 1 then
        return true
    end

    if activeQuest == nil then
        if not quest.canAcceptQuest(player) then
            return true
        end

        if player:addQuest(quest.questId) == false then
            return true
        end

        activeQuest = player:getQuest(quest.questId)
    end

    bahamut.questItems.giveKeyItem(player, bahamut.item.CEREMONY_INVITATION)
    quest:advanceFresh(player, activeQuest, 0, 10, 0, 'orders:accepted')
    return true
end

-- Calibration, not retail: the retail text for an unready member is unidentified.
local memberNotReadyText = 'A party member is not ready to enter this duty.'

-- Retail asks 'Duty calls' on the path below the amphitheatre (f8urd61bwpA 1:45, 9QbPDADctoI 1:25,
-- UiYUjKjN_WA 00:49). processEvent005 plays com0g610 and fades in after the warp
-- (xivl-client-scripts:docs/quest-event-client-contracts.md, Com0g5.processEvent005).
local function ceremonyOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), ceremonyPost, 14, 6) then
        player:endEvent()
        return
    end

    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        player:endEvent()
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent005')
    player:endEvent()
    if quest:advanceFresh(player, activeQuest, 10, 20, 1, 'ceremony:attended') then
        -- Retail retires the invitation silently before the Papalymo step (f8urd61bwpA 7:20 journal).
        removeKeyItem(player, bahamut.item.CEREMONY_INVITATION)
        quest:kickNoticeDirector(player)
        getWorldManager():warpToPrivateArea(player, pastArea, amphitheatreType,
            amphitheatreLanding.x, amphitheatreLanding.y, amphitheatreLanding.z, amphitheatreLanding.rot)
    end
end

-- Calibration, not retail: a player outside the amphitheatre instance is asked back in.
local function amphitheatreReturnOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), ceremonyPost, 14, 6) then
        player:endEvent()
        return
    end

    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'instanceAreaJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 20) then
        return
    end

    getWorldManager():warpToPrivateArea(player, pastArea, amphitheatreType,
        amphitheatreLanding.x, amphitheatreLanding.y, amphitheatreLanding.z, amphitheatreLanding.rot)
end

-- 010, 011 and 012 form one talk turn (xivl-client-scripts:docs/quest-event-client-contracts.md).
-- Retail logs Earthbreaker, then loads back to the public gate (f8urd61bwpA 7:00-7:15, 9QbPDADctoI 8:26-8:36).
local function papalymoCityOnTrigger(player, npc, activeQuest)
    for _, event in ipairs({ 'processEvent010', 'processEvent011', 'processEvent012' }) do
        callClientFunction(player, 'delegateEvent', player, activeQuest, event)
        if not bahamut.quest.isSameRun(quest, player, activeQuest, 20) then
            player:endEvent()
            return
        end
    end

    player:endEvent()
    if not bahamut.questItems.giveKeyItem(player, bahamut.item.EARTHBREAKER) then
        return
    end

    removeKeyItem(player, bahamut.item.CEREMONY_INVITATION)
    if quest:advanceFresh(player, activeQuest, 20, 30, 2, 'earthbreaker:received') and player:getPrivateArea() ~= nil then
        getWorldManager():warpToPublicArea(player, gateReturn.x, gateReturn.y, gateReturn.z, gateReturn.rot)
    end
end

-- Retail runs the duty in a private copy of the Rootslake (FuGXsBkM3IM 4:44, 9QbPDADctoI 9:01).
local function fieldOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), bahamut.companyFieldPosts.theirFinestHour, 14, 6) then
        player:endEvent()
        return
    end

    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'field')
    if entrants == nil then
        if refusal == 'partyTooLarge' then
            -- 'A maximum of 3 members may participate in this content.' (QlqPZF4cTa4 17:40).
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.CONTENT_MEMBER_LIMIT, bahamut.messageType.SYSTEM,
                quest.contentAreas.field.maxPartySize)
        else
            player:sendMessage(bahamut.messageType.SYSTEM, '', memberNotReadyText)
        end

        player:endEvent()
        return
    end

    -- Retail asks 'Duty calls. Do you wish to proceed with ...' (worldMaster row 25015;
    -- FuGXsBkM3IM 4:42, 9QbPDADctoI 8:59).
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return
    end

    -- The win disposes of Earthbreaker, so a lost or refused one is re-granted for the retry.
    if not bahamut.questItems.giveKeyItem(player, bahamut.item.EARTHBREAKER) then
        return
    end

    quest:enterContent(player, 'field', bahamut.companyFieldPosts.theirFinestHour, entrants)
end

-- Retail asks 'Enter this instance?' on the post after the win (FuGXsBkM3IM 6:29, 9QbPDADctoI 10:47,
-- UiYUjKjN_WA 09:23).
local function rootslakeOnPush(player, npc, activeQuest)
    if player:isDead() or player:getPrivateArea() ~= nil or not bahamut.utils.withinPost(player:getPos(), bahamut.companyFieldPosts.theirFinestHour, 14, 6) then
        player:endEvent()
        return
    end

    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'instanceAreaJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 40) then
        return
    end

    getWorldManager():warpToPrivateArea(player, pastArea, rootslakeType,
        bahamut.companyFieldPosts.theirFinestHour.x, bahamut.companyFieldPosts.theirFinestHour.y,
        bahamut.companyFieldPosts.theirFinestHour.z, bahamut.companyFieldPosts.theirFinestHour.rot)
end

-- The first talk plays arg4 0 alone (sCHYiUi-444 5:57-6:06). Calibration: arg4 1 on the second
-- talk and arg4 2, the row 47 repeat line, on every talk after.
local function papalymoFieldOnTrigger(player, npc, activeQuest)
    local talks = quest:getCharVar(player, 'PapalymoTalks')
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent020', math.min(talks, 2))
    player:endEvent()
    if talks < 2 and bahamut.quest.isSameRun(quest, player, activeQuest, 40) then
        quest:setCharVar(player, 'PapalymoTalks', talks + 1)
    end
end

-- arg4 1 selects the lines for a player who has finished the other two companies'
-- fifth quests, by the matching branches of Com0u5 and Com0l5. Retail goes straight
-- to Urianger without Papalymo (FuGXsBkM3IM 6:36-6:48).
local function uriangerOnTrigger(player, npc, activeQuest)
    -- A paid milestone only retries completion. Otherwise refuse before the talk
    -- shows a seal total the wallet cannot take.
    local unpaid = quest:getCharVar(player, 'Milestone:completion:event') == 0
    if unpaid and bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        player:endEvent()
        return
    end

    local servedAll = player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.BURNING_MAN) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent030', servedAll and 1 or 0)
    -- Retail shows the reward window after the talk (sCHYiUi-444 7:54, FuGXsBkM3IM 8:32). sqrwa goes
    -- before the completion, which clears the handle a queued delegate carries. EXP, 1, then slot
    -- selectors follows the retail War0j1 sqrwa (xivl-decomp:docs/script/job-action-grants.md).
    -- Selector 5 naming the seal block (row 111605 columns 55 and 57,
    -- xivl-client-data:docs/grand-company-reward-rows.md) is not yet in tracked evidence.
    if unpaid and bahamut.quest.isSameRun(quest, player, activeQuest, 40) then
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 5)
    end

    -- A refused settlement aborts the rest of the batch, so the event ends first.
    player:endEvent()
    local settled = quest:advanceFresh(player, activeQuest, 40, 50, 4, 'completion:event', true)
    if settled or not player:hasQuest(quest.questId) then
        removeKeyItem(player, bahamut.item.EARTHBREAKER)
        removeKeyItem(player, bahamut.item.CEREMONY_INVITATION)
        -- Retail loads back to the public Rootslake after the reward (FuGXsBkM3IM 8:33, 9QbPDADctoI 14:44).
        if player:getPrivateArea() ~= nil then
            getWorldManager():warpToPublicArea(player,
                bahamut.companyFieldPosts.theirFinestHour.x, bahamut.companyFieldPosts.theirFinestHour.y,
                bahamut.companyFieldPosts.theirFinestHour.z, bahamut.companyFieldPosts.theirFinestHour.rot)
        end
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
            return prog == 10
        end,
        -- followEvent005 repeats row 9's 'Hurry to Mih Khetto's Amphitheatre...'. Binding it to
        -- Fulke's Prog 10 talk is inferred from the client script.
        [bahamut.zone.ADDERS_NEST] = { ['Serpent_Fulke'] = quest:progressEvent('followEvent005') },
        [bahamut.zone.GRIDANIA_206] = { ['Com0g5_Ceremony'] = { onPush = ceremonyOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 20
        end,
        -- Ceinguled, Telent and Zuzupoja speak the 010_2 to 010_4 lines in the instance (b0cOBp8V3PI).
        -- Speaker inferred for 010_1 (O'dhinek) and 010_5 (Sansa), whose nameplates stand in the
        -- instance with no spoken line seen (sCHYiUi-444 3:52, f8urd61bwpA 7:00).
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Com0g5_Ceremony'] = { onPush = amphitheatreReturnOnPush },
            ['Com0g5_Papalymo_City'] = { onTrigger = papalymoCityOnTrigger },
            ['Com0g5_Odhinek'] = quest:progressEvent('processEvent010_1'),
            ['Com0g5_Ceinguled'] = quest:progressEvent('processEvent010_2'),
            ['Com0g5_Telent'] = quest:progressEvent('processEvent010_3'),
            ['Com0g5_Zuzupoja'] = quest:progressEvent('processEvent010_4'),
            ['Com0g5_Sansa'] = quest:progressEvent('processEvent010_5'),
        },
    },
    {
        check = function(player, prog)
            return prog == 30
        end,
        [bahamut.zone.SOUTH_SHROUD] = { ['Com0g5_Battle_Entry'] = { onPush = fieldOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 40
        end,
        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Com0g5_Battle_Entry'] = { onPush = rootslakeOnPush },
            ['Com0g5_Papalymo_Field'] = { onTrigger = papalymoFieldOnTrigger },
            ['Com0g5_Urianger_Field'] = { onTrigger = uriangerOnTrigger },
        },
    },
}

return quest
