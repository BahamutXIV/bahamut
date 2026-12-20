-----------------------------------
-- Quest: Never the Twain Shall Meet
-- Quest ID: 110004
-- Quest Actor: Man2l0
-- Wiki: https://bahamut.miraheze.org/wiki/Never_the_Twain_Shall_Meet
-- Seq 65535: offered by Baderon
-- Seq 0: Hob at the Limsa docks
-- Seq 10: the ship-hold echo
-- Seq 15: the ship hold, duel prompt on the stairs
-- Seq 20: the deck duel
-- Seq 35: Baderon's briefing after the duel
-- Seq 37: the sea-field outcrop
-- Seq 40: Baderon's outcrop-report linkpearl
-- Seq 42: the Musketeers' Guild visit
-- Seq 45: Isaudorel's briefing
-- Seq 50: the Gods' Grip visit
-- Seq 55: the sea echo with Y'shtola
-- Seq 70: Baderon's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET, 'Quest/QuestDirectorMan2l001')

quest.rewards =
{
    -- 30000 gil and 500 exp per the eLeMeN walkthrough row for 110004
    -- (xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-walkthroughs.csv); Parley is the client's own reward slot 4 for this quest, kind 302 payload 29497 in quest_new_reward.csv row 110004.
    ['completion:event'] = { exp = 500, gil = 30000, commands = { bahamut.command.PARLEY } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.LEGENDS_ADRIFT)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 70
end

quest.contentAreas =
{
    duel =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man2l001',
        content = 'SimpleContentMan2l001',
        contentZoneId = bahamut.zone.RHOTANO_SEA,
        from = 'currentArea',
    },
}

local npcLsMsgs =
{
    { 40, 41 }, -- armed by the SEQ_037 push, read at 40
}

-- A pearl call is readable at the phase that armed it and at the phase its read
-- advances to, so both phases select the same pack.
local npcLsPackByPhase =
{
    [40] = 1,
    [42] = 1,
}

local npcLsAdvance =
{
    [40] = { to = 42, milestone = 'linkshell:042' },
}

local isInEcho = quest.inPrivateArea
local isOutOfEcho = quest.outOfPrivateArea

quest.phases =
{
    [65535] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.MAP },
        },
    },

    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TRIGGER_DOCKS, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.HOB,           icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.BADERON,
        },

        markers = { bahamut.journalMarker.neverTheTwainShallMeet.HOB },
    },

    [10] =
    {
        enpcs =
        {
            -- The docks re-entry is icon-less at SEQ_010 and SEQ_015.
            { enpc = bahamut.enpcClass.TRIGGER_DOCKS,   icon = bahamut.questIcon.NONE, talk = false, push = true },
            bahamut.enpcClass.HOB,
            bahamut.enpcClass.BARRACUDA_KNIGHT1,
            bahamut.enpcClass.BARRACUDA_KNIGHT2,
            { enpc = bahamut.enpcClass.EVENTDOOR_SHIP1, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers =
        {
            { marker = bahamut.journalMarker.neverTheTwainShallMeet.HOLD_DOOR, when = isInEcho },
            { marker = bahamut.journalMarker.neverTheTwainShallMeet.HOB,       when = isOutOfEcho },
        },
    },

    [15] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TRIGGER_DOCKS,     icon = bahamut.questIcon.NONE, talk = false, push = true },
            bahamut.enpcClass.HOB,
            bahamut.enpcClass.BARRACUDA_KNIGHT1,
            bahamut.enpcClass.BARRACUDA_KNIGHT2,
            { enpc = bahamut.enpcClass.EVENTDOOR_SHIP2,   icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.TRIGGER_DUTYSTART, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers =
        {
            { marker = bahamut.journalMarker.neverTheTwainShallMeet.DECK_DOOR, when = isInEcho },
            { marker = bahamut.journalMarker.neverTheTwainShallMeet.HOB,       when = isOutOfEcho },
        },
    },

    -- The journal sits at 20 for the whole duel, across a fail and its retry,
    -- so every boarding route stays live while the duty phase is current.
    [20] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TRIGGER_DOCKS,     icon = bahamut.questIcon.NONE, talk = false, push = true },
            bahamut.enpcClass.HOB,
            bahamut.enpcClass.BARRACUDA_KNIGHT1,
            bahamut.enpcClass.BARRACUDA_KNIGHT2,
            { enpc = bahamut.enpcClass.EVENTDOOR_SHIP2,   icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.TRIGGER_DUTYSTART, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers =
        {
            { marker = bahamut.journalMarker.neverTheTwainShallMeet.DECK_DOOR, when = isInEcho },
            { marker = bahamut.journalMarker.neverTheTwainShallMeet.HOB,       when = isOutOfEcho },
        },
    },

    [35] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.neverTheTwainShallMeet.BADERON },
    },

    [37] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TRIGGER_SEAFLD, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.BADERON,
        },

        markers = { bahamut.journalMarker.neverTheTwainShallMeet.SEAFIELD_OUTCROP },
    },

    -- SEQ_040 (awaiting the pearl) declares nothing: entering it drains the
    -- ENpc list and shows no marker until the pearl reads.

    [42] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ECHO_EXIT_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.BADERON,
        },

        markers = { bahamut.journalMarker.neverTheTwainShallMeet.MSK_GUILD },
    },

    [45] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ISAUDOREL, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.neverTheTwainShallMeet.ISAUDOREL },
    },

    [50] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TRIGGER_SEAFLD2, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.ISAUDOREL,
        },

        markers = { bahamut.journalMarker.neverTheTwainShallMeet.GODS_GRIP },
    },

    [55] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TRIGGER_SEAFLD2, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.TRIGGER_SEAFLD3, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.YSHTOLA,
        },

        markers =
        {
            { marker = bahamut.journalMarker.neverTheTwainShallMeet.SEA_ECHO,  when = isInEcho },
            { marker = bahamut.journalMarker.neverTheTwainShallMeet.GODS_GRIP, when = isOutOfEcho },
        },
    },

    [70] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.PLATE },
        },

        markers = { bahamut.journalMarker.neverTheTwainShallMeet.BADERON },
    },
}

quest.onNpcLS = function(player, activeQuest, from, msgStep)
    if from == 1 then
        local sequence = quest:getProg(player)
        local pack = npcLsPackByPhase[sequence]

        if pack ~= nil then
            player:sendGameMessageLocalizedDisplayName(
                activeQuest,
                npcLsMsgs[pack][msgStep],
                bahamut.messageType.NPC_LINKSHELL,
                bahamut.displayName.BADERON)

            if msgStep >= #npcLsMsgs[pack] then
                activeQuest:endOfNpcLsMsgs()
            else
                activeQuest:readNpcLsMsg()
            end

            local advance = npcLsAdvance[sequence]
            if advance ~= nil then
                quest:advanceTo(player, advance.to, advance.milestone)
            end
        end
    end

    player:endEvent()
end

quest.onStart = quest:startHook()

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET)
    if activeQuest == nil then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'questBaseRewardSeting')

    player:endEvent()
    waitForSignal('duelFought')

    -- Every park can outlive its handle, so each waiter step resolves the quest
    -- again and stops unless the deck duel is still the live phase.
    if quest:getActiveAt(player, 20) == nil then
        return
    end

    wait(2)
    if quest:getActiveAt(player, 20) == nil then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    activeQuest = quest:getActiveAt(player, 20)
    if activeQuest == nil then
        return
    end

    -- The content script records the survivor: 1 = Emerick, else Merodaulyn.
    local winner = quest:getCharVar(player, 'DuelWinner')
    if winner ~= 1 then
        winner = 2
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent020', winner)
    activeQuest = quest:getActiveAt(player, 20)
    if activeQuest == nil then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'duel:outcome',
            prog = { from = 20, to = 35 },
            journal = { phase = 35 },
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
    getWorldManager():changeZone(player, nil, 0, 15, -639.325, 1.000, 403.967, 1.655, bahamut.zone.LIMSA_LOMINSA_230)
end

-- Prog and journal move together once, on the first duty start; a retry
-- after a fail skips this because the journal already sits at 20.
local function advanceToDuel(player, activeQuest)
    local result = quest:transition(player,
        {
            milestone = 'duel:start',
            prog = { from = 15, to = 20 },
            journal = { phase = 20 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    return result
end

local function startDeckDuel(player, activeQuest)
    local contentArea = quest:createContentArea(player, 'duel')
    if contentArea == nil then
        player:endEvent()
        return
    end

    local director = contentArea:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:setLoginDirector(director)

    quest:delegate(player, activeQuest, 'processEvent013')

    if activeQuest:getPhase() ~= 20 then
        advanceToDuel(player, activeQuest)
    end

    player:endEvent()

    -- Kick must ride the warp flush. Earlier delivery corrupts the notice record.
    player:kickEvent(director, 'noticeEvent', true)

    getWorldManager():changeZoneContent(player, contentArea, 1829.296, 16.347, 1825.281, -0.023, 16)
end

-- The client's answer to the duty confirm is the delegate's own result.
-- A decline closes the window where the player stands; the hold stairs
-- also walk a decliner back out to the interior deck, the hold's only exit.
local function confirmDeckDuel(player, activeQuest, declineToDeck)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    if answer ~= 1 then
        player:endEvent()
        if declineToDeck then
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 0, 1821.675, 10.352, 1814.964, 2.288)
        end

        return
    end

    startDeckDuel(player, activeQuest)
end

-- Returns true when an in-echo branch owned Hob's round-trip talk, accepted
-- or declined, so a decline never falls through to the public flavor line.
local function hobOnTalk(player, activeQuest, sequence)
    if player:getZoneId() == bahamut.zone.LIMSA_LOMINSA_230 and isInEcho(player) then
        local accepted = callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent010_2')
        player:endEvent()
        if accepted == 1 then
            if sequence >= 15 then
                getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 0, 15, 1828.785, 11.852, 1829.200, -1.675, bahamut.zone.RHOTANO_SEA)
            else
                getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 0, 15, 1831.541, 16.352, 1834.920, 1.569, bahamut.zone.RHOTANO_SEA)
            end
        end

        return true
    elseif player:getZoneId() == bahamut.zone.RHOTANO_SEA and isInEcho(player) then
        local accepted = callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent011_2')
        player:endEvent()
        if accepted == 1 then
            getWorldManager():changeZone(player, nil, 0, 15, -639.325, 1.000, 403.967, 1.655, bahamut.zone.LIMSA_LOMINSA_230)
        end

        return true
    end

    return false
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    -- TRIGGER_DOCKS is a standing re-entry push across the whole boarding
    -- span: it only returns the player to the docks instance if they left it.
    if sequence >= 0 and sequence <= 20 and classId == bahamut.enpcClass.TRIGGER_DOCKS then
        player:endEvent()
        getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 8, -631.930, 2.000, 391.750, -0.050)
        return
    end

    if sequence == 10 then
        if classId == bahamut.enpcClass.EVENTDOOR_SHIP1 then
            quest:delegate(player, activeQuest, 'processEvent012')
            player:endEvent()
            quest:advanceTo(player, 15, 'hob:hold')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 1, 1823.579, -61.650, 1816.102, 2.420)
            return
        end
    elseif sequence == 15 or sequence == 20 then
        if classId == bahamut.enpcClass.EVENTDOOR_SHIP2 then
            -- The hold's stairs push launches the duel; the interior trigger
            -- remains the retry route after a fail.
            confirmDeckDuel(player, activeQuest, true)
            return
        elseif classId == bahamut.enpcClass.TRIGGER_DUTYSTART then
            confirmDeckDuel(player, activeQuest, false)
            return
        end
    elseif sequence == 37 then
        if classId == bahamut.enpcClass.TRIGGER_SEAFLD then
            quest:delegate(player, activeQuest, 'processEvent060')
            activeQuest:newNpcLsMsg(1)
            advanced = quest:advanceTo(player, 40, 'seafield:report') == 'applied'
        end
    elseif sequence == 42 then
        if classId == bahamut.enpcClass.ECHO_EXIT_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent070')
            advanced = quest:advanceTo(player, 45, 'msk:guild') == 'applied'
        end
    elseif sequence == 50 then
        if classId == bahamut.enpcClass.TRIGGER_SEAFLD2 then
            quest:delegate(player, activeQuest, 'processEvent080')
            player:endEvent()
            quest:advanceTo(player, 55, 'seafield:echo')
            getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 3, 15, 198.314, 25.928, 1186.126, 1.600, bahamut.zone.LOWER_LA_NOSCEA)
            return
        end
    elseif sequence == 55 then
        if classId == bahamut.enpcClass.TRIGGER_SEAFLD3 then
            quest:delegate(player, activeQuest, 'processEvent081')
            player:endEvent()
            quest:advanceTo(player, 70, 'seafield:closing')
            getWorldManager():changeZone(player, nil, 0, 15, -435.501, 40.000, 202.698, -2.152, bahamut.zone.LIMSA_LOMINSA)
            return
        elseif classId == bahamut.enpcClass.TRIGGER_SEAFLD2 then
            -- Re-pushing the earlier trigger at SEQ_055 re-enters the sub-echo
            -- without moving the journal.
            quest:delegate(player, activeQuest, 'processEvent080')
            player:endEvent()
            getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 3, 15, 198.314, 25.928, 1186.126, 1.600, bahamut.zone.LOWER_LA_NOSCEA)
            return
        end
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if sequence == 0 then
        if classId == bahamut.enpcClass.HOB then
            if player:getZoneId() == bahamut.zone.LIMSA_LOMINSA_230 and isInEcho(player) then
                quest:delegate(player, activeQuest, 'processEvent010')
                player:endEvent()
                quest:advanceTo(player, 10, 'hob:aboard')
                getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 0, 15, 1831.541, 16.352, 1834.920, 1.569, bahamut.zone.RHOTANO_SEA)
                return
            end

            quest:delegate(player, activeQuest, 'processEvent010_3')
        elseif classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent000_2')
        end
    elseif sequence >= 10 and sequence <= 20 then
        if classId == bahamut.enpcClass.HOB then
            if hobOnTalk(player, activeQuest, sequence) then
                return
            end

            quest:delegate(player, activeQuest, 'processEvent010_3')
        elseif classId == bahamut.enpcClass.BARRACUDA_KNIGHT1 then
            quest:delegate(player, activeQuest, 'processEvent011_3')
        elseif classId == bahamut.enpcClass.BARRACUDA_KNIGHT2 then
            quest:delegate(player, activeQuest, 'processEvent011_4')
        end
    elseif sequence == 35 then
        if classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent050')
            advanced = quest:advanceTo(player, 37, 'baderon:briefing') == 'applied'
        end
    elseif sequence == 37 then
        if classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent050_2')
        end
    elseif sequence == 42 then
        if classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent060_2')
        end
    elseif sequence == 45 then
        if classId == bahamut.enpcClass.ISAUDOREL then
            quest:delegate(player, activeQuest, 'processEvent075')
            -- Texts 66, 67 and 116 play back to back inside the tower chain (byo1iCZaLM8 00:05:41-00:06:11; LkI5T2Jx608 00:00:20).
            quest:delegate(player, activeQuest, 'processEvent075_2')
            advanced = quest:advanceTo(player, 50, 'isaudorel:briefing') == 'applied'
        end
    elseif sequence == 50 then
        -- Isaudorel speaks texts 139/140 after the tower journal update
        -- (byo1iCZaLM8 00:06:21-00:06:26).
        if classId == bahamut.enpcClass.ISAUDOREL then
            quest:delegate(player, activeQuest, 'processEvent075_3')
        end
    elseif sequence == 55 then
        if classId == bahamut.enpcClass.YSHTOLA then
            quest:delegate(player, activeQuest, 'processEvent080_2')
        end
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

local completeForBaderon = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 71 },
        journal = { phase = 71 },
    })

local function baderonTurnInOnFinish(player, npc, activeQuest)
    -- Apply the transition only after the reward dialog resumes.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if completeForBaderon(player, npc, activeQuest) == 'applied' then
        player:completeQuest(bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET)
    end
end

local acceptFromBaderon = quest:chainOffer('processEvent000', 'Man2l0')

quest.offers =
{
    {
        -- OFFER clears What a Pirate Wants' DEFAULT on this Baderon bucket.
        -- Legends Adrift holds the same tier but its offer stops matching once
        -- it is complete, which is this leg's acceptance precondition.
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Baderon'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromBaderon,
            },
        },
    },
}

quest.sections =
{
    -- Baderon pays out the tale at the Drowning Wench. ACTIVE clears What a
    -- Pirate Wants' DEFAULT. Legends Adrift's ACTIVE turn-in cannot match at
    -- the same time because this leg needs it complete.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 70
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Baderon'] =
            {
                onTrigger = function(player, npc, activeQuest, eventName)
                    -- Client contract: the current max level (era wiki); texts 147/148 branch on 18.
                    return quest:progressEvent('processEvent081_2', quest.highestClassLevel(player))
                end,
            },

            onFinish =
            {
                ['processEvent081_2'] = baderonTurnInOnFinish,
            },
        },
    },
}

return quest
