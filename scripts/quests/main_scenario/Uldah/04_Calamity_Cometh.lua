-----------------------------------
-- Quest: Calamity Cometh
-- Quest ID: 110012
-- Quest Actor: Man2u0
-- Wiki: https://bahamut.miraheze.org/wiki/Calamity_Cometh
-- Seq 65535: offered by Momodi
-- Seq 0: Rururaji at the chocobo stables
-- Seq 5: the coach ride to the Nanawa Mines
-- Seq 10: the minemite fight
-- Seq 15: Nogeloix at the Phrontistery
-- Seq 20: the Phrontistery sickroom antechamber
-- Seq 25: the Phrontistery sickroom and F'lhaminn's scene
-- Seq 30: the corridor collapse and Momodi's linkpearl
-- Seq 35: the Camp Black Brush sighting
-- Seq 40: the Arrzaneth Ossuary approach
-- Seq 45: the Arrzaneth Ossuary crypt scene
-- Seq 50: the crypt's closing chain
-- Seq 55: the Quicksand awakening and reward
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.CALAMITY_COMETH, 'Quest/QuestDirectorMan2u001')

quest.rewards =
{
    -- 500 exp and 30000 gil per the client's quest_new_reward.csv row 110012; three
    -- 2010-era captures read 40,000 gil instead (RUJGDgFncDY 00:09:17, Tl4kqoIHHAA
    -- 00:09:59, cOfknKrNgc8 00:05:37). Parley is reward slot 4 of that same row,
    -- kind 302 payload 29497.
    ['completion:event'] = { exp = 500, gil = 30000, commands = { bahamut.command.PARLEY } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.GOLDEN_SACRIFICES)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 55
end

quest.contentAreas =
{
    minemites =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man2u001',
        content = 'SimpleContentMan2u001',
        contentZoneId = bahamut.zone.CENTRAL_THANALAN,
        from = 'currentArea',
    },
}

-- Every line here answers in place and never moves the journal. The reminder
-- owners follow the client's own man2u0 text sheet, crowd and named NPC alike.
local chatterByPhase =
{
    [0] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent000_2',
    },

    [5] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent000_2',
    },

    [10] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent000_2',
    },

    [15] =
    {
        [bahamut.enpcClass.NOGELOIX] = 'processEvent030_2',
    },

    -- The sickroom crowd answers the same lines whether Frondale's Phrontistery
    -- still holds them at the antechamber or the sickroom proper.
    [20] =
    {
        [bahamut.enpcClass.NOGELOIX] = 'processEvent030_2',
        [bahamut.enpcClass.WORRISOME_ASSISTANT] = 'processEvent040_2',
        [bahamut.enpcClass.WELL_WASHED_LEECH] = 'processEvent040_4',
        [bahamut.enpcClass.CHAPEAUED_CHAP] = 'processEvent040_5',
    },

    [25] =
    {
        [bahamut.enpcClass.NOGELOIX] = 'processEvent030_2',
        [bahamut.enpcClass.FLHAMINN] = 'processEvent050_2',
        [bahamut.enpcClass.WORRISOME_ASSISTANT] = 'processEvent040_2',
        [bahamut.enpcClass.WELL_WASHED_LEECH] = 'processEvent040_4',
        [bahamut.enpcClass.CHAPEAUED_CHAP] = 'processEvent040_5',
    },

    [30] =
    {
        [bahamut.enpcClass.WORRISOME_ASSISTANT] = 'processEvent040_2',
        [bahamut.enpcClass.WELL_WASHED_LEECH] = 'processEvent040_4',
        [bahamut.enpcClass.CHAPEAUED_CHAP] = 'processEvent040_5',
    },

    [35] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent065_2',
        [bahamut.enpcClass.WORRISOME_ASSISTANT] = 'processEvent040_2',
        [bahamut.enpcClass.WELL_WASHED_LEECH] = 'processEvent040_4',
        [bahamut.enpcClass.CHAPEAUED_CHAP] = 'processEvent040_5',
    },

    [40] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent070_2',
    },

    [45] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent070_2',
    },

    [50] =
    {
        [bahamut.enpcClass.MOMODI] = 'processEvent070_2',
    },
}

local isInEcho = quest.inPrivateArea
local isOutOfEcho = quest.outOfPrivateArea

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.RURURAJI, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MOMODI,
        },

        markers = { bahamut.journalMarker.calamityCometh.RURURAJI },
    },

    -- The coach hook steps through 5 inside one handler; a logout mid-scene
    -- lands here, so the stables route stays armed.
    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.RURURAJI, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MOMODI,
        },

        markers = { bahamut.journalMarker.calamityCometh.RURURAJI },
    },

    -- The duty owns the journal at 10 across a fail and its retry, so the
    -- stables route back into the fight stays armed while the phase is current.
    [10] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.RURURAJI, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MOMODI,
        },

        -- The stables marker only shows outside the fight's content area.
        markers =
        {
            { marker = bahamut.journalMarker.calamityCometh.RURURAJI, when = isOutOfEcho },
        },
    },

    [15] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.WARD_DOOR, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.NOGELOIX,
        },

        markers = { bahamut.journalMarker.calamityCometh.PHRONTISTERY },
    },

    [20] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SICKROOM_TRIGGER,            icon = bahamut.questIcon.HIDE, talk = false, push = true },
            -- Wire value 3 renders "!" on the client. A push row that only
            -- moves the player states NONE. A row that advances the story keeps HIDE.
            { enpc = bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER, icon = bahamut.questIcon.NONE, talk = false, push = true },
            { enpc = bahamut.enpcClass.WARD_DOOR,                   icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.NOGELOIX,
            bahamut.enpcClass.WORRISOME_ASSISTANT,
            bahamut.enpcClass.WELL_WASHED_LEECH,
            bahamut.enpcClass.CHAPEAUED_CHAP,
        },

        -- Outside the interior the journal points back at the Phrontistery door.
        markers =
        {
            { marker = bahamut.journalMarker.calamityCometh.SICKROOM_DOOR, when = isInEcho },
            { marker = bahamut.journalMarker.calamityCometh.PHRONTISTERY,  when = isOutOfEcho },
        },
    },

    [25] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SICKROOM_EXIT_TRIGGER,     icon = bahamut.questIcon.NONE, talk = false, push = true },
            { enpc = bahamut.enpcClass.PHRONTISTERY_EXIT_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.WARD_DOOR,                 icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.NOGELOIX,
            bahamut.enpcClass.FLHAMINN,
            bahamut.enpcClass.WORRISOME_ASSISTANT,
            bahamut.enpcClass.WELL_WASHED_LEECH,
            bahamut.enpcClass.CHAPEAUED_CHAP,
        },

        markers =
        {
            { marker = bahamut.journalMarker.calamityCometh.SICKROOM,     when = isInEcho },
            { marker = bahamut.journalMarker.calamityCometh.PHRONTISTERY, when = isOutOfEcho },
        },
    },

    -- The pearl carries this phase, so only the corridor's way out is armed.
    [30] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER, icon = bahamut.questIcon.NONE, talk = false, push = true },
            bahamut.enpcClass.WORRISOME_ASSISTANT,
            bahamut.enpcClass.WELL_WASHED_LEECH,
            bahamut.enpcClass.CHAPEAUED_CHAP,
        },
    },

    [35] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BLACKBRUSH_TRIGGER,          icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER, icon = bahamut.questIcon.NONE, talk = false, push = true },
            bahamut.enpcClass.MOMODI,
            bahamut.enpcClass.WORRISOME_ASSISTANT,
            bahamut.enpcClass.WELL_WASHED_LEECH,
            bahamut.enpcClass.CHAPEAUED_CHAP,
        },

        markers = { bahamut.journalMarker.calamityCometh.BLACKBRUSH },
    },

    [40] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ARRZANETH_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.MOMODI,
        },

        markers = { bahamut.journalMarker.calamityCometh.ARRZANETH },
    },

    [45] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.CRYPT_TRIGGER,     icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.ARRZANETH_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.MOMODI,
        },

        markers =
        {
            { marker = bahamut.journalMarker.calamityCometh.CRYPT,     when = isInEcho },
            { marker = bahamut.journalMarker.calamityCometh.ARRZANETH, when = isOutOfEcho },
        },
    },

    -- The crypt handler steps through 50 on its way to the Quicksand landing.
    [50] =
    {
        enpcs =
        {
            bahamut.enpcClass.MOMODI,
        },
    },

    [55] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.MOMODI, icon = bahamut.questIcon.PLATE },
        },
    },
}

-- Momodi's linkpearl about the guard sent out to Camp Black Brush.
local npcLsMsgBlackBrush = { 72, 73, 154 }

-- A pearl call is readable at the phase that armed it and at the phase its
-- read advances to, so both phases select the same pack.
quest.npcLsFlow =
{
    sender = bahamut.displayName.MOMODI,
    packs =
    {
        [30] = npcLsMsgBlackBrush,
        [35] = npcLsMsgBlackBrush,
    },
    advances =
    {
        [30] = { to = 35, milestone = 'linkshell:035' },
    },
}

quest.onStart = quest:startHook()

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.CALAMITY_COMETH)
    if activeQuest == nil then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'questBaseRewardSeting')

    player:endEvent()
    waitForSignal('minemitesRouted')

    -- Every park can outlive its handle, so each waiter step resolves the quest
    -- again and stops unless the minemite fight is still the live phase.
    if quest:getActiveAt(player, 10) == nil then
        return
    end

    wait(2)
    if quest:getActiveAt(player, 10) == nil then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    activeQuest = quest:getActiveAt(player, 10)
    if activeQuest == nil then
        return
    end

    quest:delegate(player, activeQuest, 'processEvent030')
    activeQuest = quest:getActiveAt(player, 10)
    if activeQuest == nil then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'minemites:routed',
            prog = { from = 10, to = 15 },
            journal = { phase = 15 },
            cause = 'coroutineComplete',
        })
    if result ~= 'applied' then
        return
    end

    -- Inside a content group the zone-in derive is skipped, so refresh here.
    activeQuest:updateENpcs()
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, -36.571, 192.000, 19.598, -3.019, bahamut.zone.ULDAH)
end

-- Prog and journal move together once, on the first duty start; a retry
-- after a fail skips this because the journal already sits at 10.
local function advanceToFight(player, activeQuest)
    local result = quest:transition(player,
        {
            milestone = 'minemites:engaged',
            prog = { from = 5, to = 10 },
            journal = { phase = 10 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    return result
end

-- Only the boarding at SEQ_000 records the coach ride; a character resuming at
-- 5, or retrying the fight from 10, takes the same route without it.
local function startMinemiteFight(player, activeQuest, recordBoarding)
    local contentArea = quest:createContentArea(player, 'minemites')
    if contentArea == nil then
        player:endEvent()
        return
    end

    local director = contentArea:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:setLoginDirector(director)

    player:endEvent()

    if recordBoarding then
        quest:advanceTo(player, 5, 'coach:boarding')
    end

    if activeQuest:getPhase() ~= 10 then
        advanceToFight(player, activeQuest)
    end

    -- Kick must ride the warp flush. Earlier delivery corrupts the notice record.
    player:kickEvent(director, 'noticeEvent', true)

    getWorldManager():changeZoneContent(player, contentArea, -117.242, 215.653, -769.757, 1.442, 16)
end

-- Rururaji doubles as this quest's coach departure while it rides its opening
-- phases; the chocobo-lender template calls this hook by name and only runs
-- its own menu when it returns false.
quest.onCoachDeparture = function(player, activeQuest)
    local sequence = quest:getProg(player)

    if sequence == 0 or sequence == 5 then
        quest:delegate(player, activeQuest, 'processEvent005')
        startMinemiteFight(player, activeQuest, sequence == 0)
        return true
    elseif sequence == 10 then
        -- The coachman's text 162/163 stands in for the scenes on a retry.
        quest:delegate(player, activeQuest, 'processEvent005_2')
        startMinemiteFight(player, activeQuest, false)
        return true
    end

    return false
end

-- The crypt chain closes the story on its own warp: the client is walked from
-- the crypt echo to the Quicksand awakening, where Momodi pays the tale out.
-- Both records land in one handler, so each states its own from: a hook's
-- getProg read is frozen at entry and would repeat 45 for the second record.
local function advanceBetween(player, activeQuest, from, to, milestone)
    local result = quest:transition(player,
        {
            milestone = milestone,
            prog = { from = from, to = to },
            journal = { phase = to },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    return result
end

local function cryptGateOnPush(player, activeQuest)
    quest:delegate(player, activeQuest, 'processEvent085')
    player:endEvent()
    if advanceBetween(player, activeQuest, 45, 50, 'crypt:echo') ~= 'applied' then
        return
    end

    if advanceBetween(player, activeQuest, 50, 55, 'crypt:awakening') ~= 'applied' then
        return
    end

    getWorldManager():changeZone(player, nil, 0, 15, -63.546, 195.000, 76.404, -2.847, bahamut.zone.ULDAH)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if sequence == 15 then
        if classId == bahamut.enpcClass.WARD_DOOR then
            -- The door class asks the client's own move question before it moves anyone,
            -- and this route answers ahead of the door template, so the ask is replayed
            -- here. A declined ask closes the window where the player stands.
            if not quest:askDoorMove(player) then
                return
            end

            quest:delegate(player, activeQuest, 'processEvent040')
            player:endEvent()
            quest:advanceTo(player, 20, 'phrontistery:entry')
            getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 8, 15, -193.517, 0.000, -160.175, 1.591, bahamut.zone.MERCHANTS_WARD)
            return
        end
    elseif sequence == 20 then
        if classId == bahamut.enpcClass.SICKROOM_TRIGGER then
            if not quest:askDoorMove(player) then
                return
            end

            quest:delegate(player, activeQuest, 'processEvent050')
            player:endEvent()
            quest:advanceTo(player, 25, 'sickroom:entry')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 9, -160.687, 0.000, -131.861, -0.578)
            return
        elseif classId == bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER then
            -- Leaves the Phrontistery without progressing; no event plays.
            player:endEvent()
            getWorldManager():changeZone(player, nil, 0, 15, -215.248, 229.500, 297.833, 2.895, bahamut.zone.ULDAH_209)
            return
        elseif classId == bahamut.enpcClass.WARD_DOOR then
            -- The Damielliot scene plays once, on the first entry at prog 15.
            -- A later entry only walks the player back inside.
            if not quest:askDoorMove(player) then
                return
            end

            player:endEvent()
            getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 8, 15, -193.517, 0.000, -160.175, 1.591, bahamut.zone.MERCHANTS_WARD)
            return
        end
    elseif sequence == 25 then
        if classId == bahamut.enpcClass.SICKROOM_EXIT_TRIGGER then
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 10, -148.108, 2.000, -178.924, -1.620)
            return
        elseif classId == bahamut.enpcClass.PHRONTISTERY_EXIT_TRIGGER then
            -- The collapse plays where the player stands and arms the pearl.
            quest:delegate(player, activeQuest, 'processEvent060')
            activeQuest:newNpcLsMsg(1)
            advanced = quest:advanceTo(player, 30, 'phrontistery:farewell') == 'applied'
        elseif classId == bahamut.enpcClass.WARD_DOOR then
            -- This push returns to the sickroom level, which sits across a zone
            -- boundary. Its scene played on the sickroom door push, so the way
            -- back in only moves the player.
            if not quest:askDoorMove(player) then
                return
            end

            player:endEvent()
            getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 9, 15, -160.687, 0.000, -131.861, -0.578, bahamut.zone.MERCHANTS_WARD)
            return
        end
    elseif sequence == 30 then
        if classId == bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER then
            -- The return trigger takes the player to public Ul'dah after the collapse.
            player:endEvent()
            getWorldManager():changeZone(player, nil, 0, 15, -215.248, 229.500, 297.833, 2.895, bahamut.zone.ULDAH_209)
            return
        end
    elseif sequence == 35 then
        if classId == bahamut.enpcClass.BLACKBRUSH_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent070')
            advanced = quest:advanceTo(player, 40, 'blackbrush:sighting') == 'applied'
        elseif classId == bahamut.enpcClass.PHRONTISTERY_RETURN_TRIGGER then
            player:endEvent()
            getWorldManager():changeZone(player, nil, 0, 15, -215.248, 229.500, 297.833, 2.895, bahamut.zone.ULDAH_209)
            return
        end
    elseif sequence == 40 then
        if classId == bahamut.enpcClass.ARRZANETH_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent080')
            player:endEvent()
            quest:advanceTo(player, 45, 'arrzaneth:approach')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 7, -250.265, 202.000, 209.839, -0.181)
            return
        end
    elseif sequence == 45 then
        if classId == bahamut.enpcClass.ARRZANETH_TRIGGER then
            -- Same-phase replay of the roadside scene; Prog does not move.
            quest:delegate(player, activeQuest, 'processEvent080')
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 7, -250.265, 202.000, 209.839, -0.181)
            return
        elseif classId == bahamut.enpcClass.CRYPT_TRIGGER then
            cryptGateOnPush(player, activeQuest)
            return
        end
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

-- The section owns Momodi's turn-in at 55 and the offer owns her before the
-- quest is held, so neither phase reaches this hook.
quest.onTalk = function(player, activeQuest, npc)
    quest:delegateChatter(player, activeQuest, npc:getActorClassId(), chatterByPhase[quest:getProg(player)])
    player:endEvent()
    activeQuest:updateENpcs()
end

-- The dust is spent when the tale closes; a run that never took it has nothing
-- to remove.
local function completeCalamityCometh(player)
    local keyItems = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
    if keyItems:hasItem(bahamut.item.NIELLEFRESNES_GOLD_DUST) then
        keyItems:removeItem(bahamut.item.NIELLEFRESNES_GOLD_DUST, 1)
    end

    player:completeQuest(bahamut.quest.mainScenario.CALAMITY_COMETH)
end

local completeForMomodi = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 60 },
        journal = { phase = 60 },
    })

local function momodiTurnInOnFinish(player, npc, activeQuest)
    -- Apply the transition only after the reward dialog resumes.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if completeForMomodi(player, npc, activeQuest) == 'applied' then
        completeCalamityCometh(player)
    end
end

local goldDustReward = { keyItems = { bahamut.item.NIELLEFRESNES_GOLD_DUST } }

-- The duty clears GoldDust when it creates the area, so the handover plays once
-- per run and later talks alternate the two reminder texts on this counter. A
-- full key item package keeps the handover for the next talk.
local function niellefresneOnTrigger(player, npc, activeQuest)
    if quest:getCharVar(player, 'GoldDust') == 0 then
        if bahamut.questReward.check(player, goldDustReward) ~= bahamut.invError.SUCCESS then
            player:endEvent()
            return
        end

        quest:delegate(player, activeQuest, 'processEvent005_3')
        bahamut.questReward.grant(player, goldDustReward)

        -- The fight reads this to know the pinch is held, which arms the lure.
        quest:setCharVar(player, 'GoldDust', 1)
        player:endEvent()
        return
    end

    local reminders = quest:getCharVar(player, 'NiellefresneReminders')
    if reminders % 2 == 0 then
        quest:delegate(player, activeQuest, 'processEvent005_4')
    else
        quest:delegate(player, activeQuest, 'processEvent005_5')
    end

    quest:setCharVar(player, 'NiellefresneReminders', reminders + 1)
    player:endEvent()
end

-- Greinfarr's first answer is his call to lure the beasts onto his blade; the
-- fight reads GreinfarrSpoke so his unprompted bark stays unsaid afterwards.
local function greinfarrOnTrigger(player, npc, activeQuest)
    if quest:getCharVar(player, 'GreinfarrSpoke') == 0 then
        quest:delegate(player, activeQuest, 'processEvent005_6')
        quest:setCharVar(player, 'GreinfarrSpoke', 1)
    else
        quest:delegate(player, activeQuest, 'processEvent005_7')
    end

    player:endEvent()
end

-- An enabled talk condition is the best supported reading of the green
-- nameplate and is unverified against a capture. The man2u0 sheet has no fight
-- line for either bystander, so the talk answers with nothing said:
-- processEvent005_3 through 005_7 are Niellefresne's and Greinfarr's lines.
local function bystanderOnTrigger(player, npc, activeQuest)
    player:endEvent()
end

local acceptFromMomodi = quest:chainOffer('processEventMomodiStart', 'Man2u0')

quest.offers =
{
    {
        -- OFFER clears Cutthroat Prices' DEFAULT on this Momodi bucket. Golden
        -- Sacrifices holds the same tier but its offer stops matching once it
        -- is complete, which is this leg's acceptance precondition.
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromMomodi,
            },
        },
    },
}

quest.sections =
{
    -- Niellefresne and Greinfarr answer inside the fight's own content area,
    -- where they are battle NPCs rather than declared ENpcs.
    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Niellefresne'] = { onTrigger = niellefresneOnTrigger },
            ['Greinfarr'] = { onTrigger = greinfarrOnTrigger },
            ['Flhaminn'] = { onTrigger = bystanderOnTrigger },
            ['Ascilia'] = { onTrigger = bystanderOnTrigger },
        },
    },

    -- Momodi pays the tale out at the Quicksand after the crypt chain lands
    -- there, the shape Baderon and Miounne use. ACTIVE clears Cutthroat Prices' DEFAULT.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 55
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] =
            {
                onTrigger = function(player, npc, activeQuest, eventName)
                    -- Client contract: the current max level; texts 179/180 branch on 18.
                    return quest:progressEvent('processEventSystemMessage', quest.highestClassLevel(player))
                end,
            },

            onFinish =
            {
                ['processEventSystemMessage'] = momodiTurnInOnFinish,
            },
        },
    },
}

-- Retail grants the pinch from an Interactions-menu command and no capture
-- ever shows it used, so the lure is this tree's reading of client man2u0
-- texts 176 to 178. The duty tick owns the messages: this hook only records
-- the cursor target and bumps the request counter the tick watches.
bahamut.itemUse.register(bahamut.item.NIELLEFRESNES_GOLD_DUST,
    function(player, itemReference, target)
        -- getPrivateArea answers a { name, type } table or nil, so the fight
        -- area is told apart by name and never by the handle itself.
        local area = player:getPrivateArea()
        if quest:getProg(player) ~= 10 or area == nil
            or area.name ~= quest.contentAreas.minemites.content then
            return
        end

        quest:setCharVar(player, 'DustLureTarget', target ~= nil and target.actorId or 0)
        quest:setCharVar(player, 'DustLureRequest',
            (quest:getCharVar(player, 'DustLureRequest') or 0) + 1)
    end)

return quest
