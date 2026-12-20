-----------------------------------
-- Quest: Of Men They Sing
-- Quest ID: 110018
-- Quest Actor: Man402
-- Wiki: https://bahamut.miraheze.org/wiki/Of_Men_They_Sing
-- Seq 0: the Path pearl's distress call and Tataru's offer; the journal sits at phase 0
-- Seq 5: accepted; the Waking Sands crowd and the Camp Nine Ivies duty ask; journal phase 1
-- Seq 10: the search duty in the East Shroud: the companion leads to the scout, then two bloodhounds; journal phase 5
-- Seq 15: the scout rescued; the report to Tataru; journal phase 15
-- Seq 16: the completion transition inside the reward notice
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.OF_MEN_THEY_SING, 'Quest/QuestDirectorMan40201')

quest.flags =
{
    CampSceneSeen = 0,
    RewardSceneSeen = 1,
    -- The duty tick raises this at the second kill; the scout's talk reads it.
    HoundsDefeated = 2,
}

quest.counters =
{
    -- The companion's dead relative, 1..4, the $E8(2) switch slot of man402 rows 132-158
    -- (1 father in most packs). Inference.
    deadRelative = 0,
}

quest.rewards =
{
    -- 39000 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv:19,
    -- 126000 gil per the client's quest_new_reward.csv row 110018.
    ['completion:event'] = { exp = 39000, gil = 126000 },
}

-- Lord Errant's payout grants this quest, so no offer consults this.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.LORD_ERRANT)
end

-- The engine prints "objectives complete!" (25225) whenever this answers true after a
-- quest write, and no retail recording of this quest shows it.
quest.canCompleteQuest = function(player)
    return false
end

quest.contentAreas =
{
    nineIvies =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man40201',
        content = 'SimpleContentMan40201',
        contentZoneId = bahamut.zone.EAST_SHROUD,
        from = 'currentArea',
    },
}

-- Tataru's public spawn and the two past copies of the Sands share the offer and the report.
quest.npcAliases =
{
    Tataru = { 'Merchward_Tataru', 'Man206_Ws_Tataru', 'Man300_Ws_Tataru' },
}

local textId = bahamut.questText.ofMenTheySing

-- xtx/displayName row 4000257 "???"; data/enums/display_name.yaml leaves the "???" rows unpinned.
local unknownSenderDisplayId = 4000257

-- The duty start; y from bahamut's zone 151 navmesh.
local nineIviesLanding = { x = 1970.677, y = 34.220, z = -1465.982, rot = 3.033 }

-- The man40220 PC record (xivl-decomp:docs/resource/man402-scene-actor-records.md), y on the navmesh.
local nineIviesExit = { x = 1870.347, y = 20.411, z = -1731.395, rot = 1.457 }

-- The Sands exit door's street landing; retail lands the report on a public Ul'dah street (CzOZbg9oq38 05:29-05:48).
local uldahStreet = { x = -216.520, y = 190.000, z = 30.500, rot = 2.320 }

-- The Sands crowd before the duty (man402 rows 108-119, 250) and after it (rows 120-131).
local sandsCrowdChatter =
{
    [bahamut.enpcClass.SERANELIEN] = 'processEvent000_1',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent000_2',
    [bahamut.enpcClass.NENEKANI] = 'pE03',
    [bahamut.enpcClass.GODFREY] = 'processEvent000_4',
    [bahamut.enpcClass.FENANA] = 'processEvent000_5',
    [bahamut.enpcClass.NONORU] = 'processEvent000_6',
    [bahamut.enpcClass.TATARU] = 'processEvent000_7',
}

local sandsReturnChatter =
{
    [bahamut.enpcClass.SERANELIEN] = 'processEvent020_1',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent020_2',
    [bahamut.enpcClass.NENEKANI] = 'pE23',
    [bahamut.enpcClass.GODFREY] = 'processEvent020_4',
    [bahamut.enpcClass.FENANA] = 'processEvent020_5',
    [bahamut.enpcClass.NONORU] = 'processEvent020_6',
}

-- Keyed by journal phase: Prog 5 is journal 1, Prog 10 (a failed run included) 5, Prog 15 15.
local chatterByPhase =
{
    [1] = sandsCrowdChatter,
    [5] = sandsCrowdChatter,
    [15] = sandsReturnChatter,
}

-- pE03 and pE23 read the companion tuple (the client's man402 script, A3..A7).
local companionChatter = { pE03 = true, pE23 = true }

local sandsCrowd =
{
    bahamut.enpcClass.SERANELIEN,
    bahamut.enpcClass.SAHJA_ZHWAN,
    bahamut.enpcClass.NENEKANI,
    bahamut.enpcClass.GODFREY,
    bahamut.enpcClass.FENANA,
    bahamut.enpcClass.NONORU,
}

-- Below level 42 the offer stays dark: no icon, off Tataru's topic list, and onTalk answers nothing.
local isLevelMet = quest:levelGate()

local isInWakingSands = quest:inZone(bahamut.zone.MERCHANTS_WARD)
local isOutOfWakingSands = quest:outOfZone(bahamut.zone.MERCHANTS_WARD)

-- The camp trigger spawns only in public zone 151; the duty's private copy shares the zone id.
local function isAtCampNineIvies(player)
    return player:getZoneId() == bahamut.zone.EAST_SHROUD and player:getPrivateArea() == nil
end

-- Retail's duty map shows no quest marker at phase 5 (_q4lTJ8V-AQ 02:49, eQdRLBgnGsc 18:36).
local function isSearchPointMarked(player)
    return player:getPrivateArea() == nil
end

quest.phases =
{
    -- Prog 0, the holder: row 223 renders at any phase 0-4, so journal 0 shows it before the
    -- accept, a recorded divergence (retail lists nothing until the offer).
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TATARU, icon = bahamut.questIcon.MAP, when = isLevelMet },
        },

        markers =
        {
            { marker = bahamut.journalMarker.ofMenTheySing.TATARU, when = isLevelMet },
        },
    },

    -- Prog 5: accepted, the camp trigger armed.
    [1] =
    {
        -- The engine-hook route answers only the classes a phase declares.
        enpcs = quest:appendEnpcs(
            {
                bahamut.enpcClass.TATARU,
                -- HIDE draws the invisible trigger's "!" on the minimap, the wiki's "(!) at (47,29)".
                { enpc = bahamut.enpcClass.NINE_IVIES_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = isAtCampNineIvies },
            }, sandsCrowd, {}),

        markers = { bahamut.journalMarker.ofMenTheySing.NINE_IVIES },
    },

    -- Prog 10: inside the duty, and after a failure or a relog, when the public trigger relaunches.
    [5] =
    {
        enpcs = quest:appendEnpcs(
            {
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.NINE_IVIES_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = isAtCampNineIvies },
            }, sandsCrowd, {}),

        markers =
        {
            { marker = bahamut.journalMarker.ofMenTheySing.SEARCH_POINT, when = isSearchPointMarked },
        },
    },

    [15] =
    {
        enpcs = quest:appendEnpcs(
            {
                { enpc = bahamut.enpcClass.TATARU, icon = bahamut.questIcon.PLATE },
            }, sandsCrowd, {}),

        markers =
        {
            { marker = bahamut.journalMarker.ofMenTheySing.MARKET_ENTRANCE, when = isOutOfWakingSands },
            { marker = bahamut.journalMarker.ofMenTheySing.TATARU_REPORT,   when = isInWakingSands },
        },
    },
}

local function delegateChatter(player, activeQuest, phase, classId)
    local chatter = chatterByPhase[phase]
    local eventName = chatter and chatter[classId]
    if eventName == nil then
        return
    end

    if companionChatter[eventName] then
        quest:delegateCompanion(player, activeQuest, eventName)
    else
        quest:delegate(player, activeQuest, eventName)
    end
end

-- Row 110018 keys its text on journal 0-4, 5-14 and exactly 15 (xtx_quest.csv row 110018 column 14),
-- so the completion stays at 15.
local journalByProg = { [0] = 0, [5] = 1, [10] = 5, [15] = 15, [16] = 15 }
quest.journalByProg = journalByProg

quest.onStart = function(player, activeQuest)
    -- End the routed event before the transition, so a rejected transition
    -- can never strand the client inside the scene.
    player:endEvent()
    -- addQuest adds no row when every scenario slot is taken.
    if activeQuest == nil then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'quest:start',
            prog = { from = quest:getProg(player), to = 0 },
            -- addQuest seeds phase 0, so this write keeps the phase and prints no 25116.
            journal = { phase = journalByProg[0] },
            -- onStart runs on the resume of Lord Errant's after-warp notice.
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    -- The distress call (man402 row 1) arms once per grant; the accept ends it.
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
end

-- Hand written rather than declared: the read quest.npcLsFlow synthesizes is
-- gated on linkshell 1, and the Path of the Twelve is its own linkshell row.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    if from == bahamut.npcLinkshell.PATH_OF_THE_TWELVE and quest:getProg(player) == 0 then
        -- Retail repeats the "???" plea on every read until the offer (1BlxrjN_vu8 00:10, 00:20).
        player:sendGameMessageLocalizedDisplayName(activeQuest, textId.SOMEONE_ANYONE_MUST_SEND_HELP,
            bahamut.messageType.NPC_LINKSHELL, unknownSenderDisplayId)
        if msgStep <= 1 then
            activeQuest:readNpcLsMsg()
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Only row 224 reads a parameter, the companion nickname at journal position 6.
quest.getJournalInformation = function(player, activeQuest)
    return 0, 0, 0, 0, 0, player:getSNpcNickname()
end

-- The relative is bahamut's choice: retail shows all four across characters and no rule.
-- Specs stub this. Calibration.
quest.rollDeadRelative = function()
    return math.random(1, 4)
end

local function getDeadRelative(activeQuest)
    local relative = activeQuest:getCounter(quest.counters.deadRelative)
    return (relative >= 1 and relative <= 4) and relative or 1
end

-- pES returns the man40200 scene result on accept and the widget's 2 on decline; reading
-- 1 or true as accept follows Lord Errant and Forever Taken.
local function tataruOfferOnTalk(player, activeQuest)
    -- The companion tuple rides pES to pE30 as A3..A7; pE10 takes the dead relative as A8.
    local answer = quest:delegateCompanion(player, activeQuest, 'pES')
    if answer ~= 1 and answer ~= true then
        return false
    end

    player:endEvent()
    activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        return true
    end

    if activeQuest:getCounter(quest.counters.deadRelative) == 0 then
        activeQuest:setCounter(quest.counters.deadRelative, quest.rollDeadRelative())
    end

    if quest:advanceTo(player, 5, 'sands:accept') == 'applied' then
        activeQuest:endOfNpcLsMsgs()
    end

    return true
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.TATARU and sequence == 0 then
        if isLevelMet(player) and tataruOfferOnTalk(player, activeQuest) then
            return
        end
    elseif classId == bahamut.enpcClass.TATARU and sequence == 15 and
        not quest:getFlag(activeQuest, 'RewardSceneSeen') then
        -- man40230 fades in only after a warp, so the report rides the after-warp
        -- director out to Ul'dah and quest.onNotice pays as it lands.
        quest:companionReport(player, activeQuest, 'pE30', uldahStreet)
        return
    else
        delegateChatter(player, activeQuest, activeQuest:getPhase(), classId)
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Tataru's topic list carries the reselect topic below level 42, where the
-- Prog 0 row answers nothing, so the quest stays off the list until then.
quest.isTalkTopicOffered = function(player, activeQuest, npc)
    return npc:getActorClassId() ~= bahamut.enpcClass.TATARU or
        quest:getProg(player) ~= 0 or isLevelMet(player)
end

-- Retail asks before any scene (1BlxrjN_vu8 01:25). man40210 plays once per character, the
-- Together We Stand precedent. Calibration.
local function startNineIviesDuty(player, activeQuest)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 then
        player:endEvent()
        return
    end

    if not quest:getFlag(activeQuest, 'CampSceneSeen') then
        -- The client's pE10 returns nothing, so its result is not read.
        quest:delegateCompanion(player, activeQuest, 'pE10', getDeadRelative(activeQuest))
        activeQuest = player:getQuest(quest.questId)
        if activeQuest == nil then
            player:endEvent()
            return
        end

        quest:setFlag(activeQuest, 'CampSceneSeen', true)
    end

    player:endEvent()

    -- A failed or relogged run re-enters at Prog 10, journal 5, with no journal write.
    if quest:getProg(player) == 5 then
        quest:advanceTo(player, 10, 'nineivies:duty')
    end

    quest:enterContent(player, 'nineIvies', nineIviesLanding)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    if npc:getActorClassId() == bahamut.enpcClass.NINE_IVIES_TRIGGER and isAtCampNineIvies(player) and
        (sequence == 5 or sequence == 10) then
        startNineIviesDuty(player, activeQuest)
        return
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Every park can outlive its handle, so each waiter step resolves the quest
-- again and stops unless the search duty is still the live phase.
local function refreshDutyQuest(player)
    return quest:getActiveAt(player, 10)
end

-- Retail unbinds in place after man40220 (CzOZbg9oq38 03:56-04:00); bahamut has no in-place
-- unbind, so the exit is a public warp onto the scene's own PC mark.
local function finishNineIviesDuty(player, actor)
    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    local activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    quest:delegateCompanion(player, activeQuest, 'pE20')
    activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    local result = quest:transition(player,
        {
            milestone = 'scout:rescued',
            prog = { from = 10, to = 15 },
            journal = { phase = journalByProg[15] },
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
    getWorldManager():changeZone(player, nil, 0, 15, nineIviesExit.x, nineIviesExit.y, nineIviesExit.z, nineIviesExit.rot, bahamut.zone.EAST_SHROUD)
end

-- The content director's notice arms the loading veil; questBaseRewardSeting lifts it.
quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.OF_MEN_THEY_SING)
    if activeQuest == nil then
        return
    end

    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    local area = player:getPrivateArea()
    activeQuest = refreshDutyQuest(player)
    if activeQuest == nil or area == nil or area.name ~= quest.contentAreas.nineIvies.content then
        activeQuest = player:getQuest(bahamut.quest.mainScenario.OF_MEN_THEY_SING)
        if activeQuest ~= nil then
            activeQuest:updateENpcs()
        end

        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    -- A parked waiter cannot advance the Prog, so the content tick owns the duty
    -- state and the transition lives in the slice that completes.
    waitForSignal(bahamut.instance.outcomes.SimpleContentMan40201.winSignal)
    if refreshDutyQuest(player) ~= nil then
        finishNineIviesDuty(player, actor)
    end
end

-- sqrwa goes before the completion, which clears the handle a queued
-- delegate carries; neither caller runs under a recorded completion.
local function payReward(player, activeQuest)
    -- The linkshell outlives the quest row, so an unread call must end before the completion.
    activeQuest:endOfNpcLsMsgs()
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = 15, to = 16 },
            journal = { phase = journalByProg[16] },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        -- Man406's holder arms Tataru's pearl, so the payout hands the story on silently.
        quest:completeAndStartSequel(player, bahamut.quest.mainScenario.FUTURES_PERFECT, true)
    end
end

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onNotice = function(player, activeQuest, target)
    if quest:getProg(player) == 15 and quest:getFlag(activeQuest, 'RewardSceneSeen') then
        dismissNowLoadingVeil(player, activeQuest)
        -- The veil lift can park the coroutine, so resolve the quest again.
        activeQuest = player:getQuest(bahamut.quest.mainScenario.OF_MEN_THEY_SING)
        if activeQuest ~= nil then
            payReward(player, activeQuest)
        end
    end

    player:endEvent()
end

-- The client ships no scout talk; after both kills a talk raises the win ahead of the settle
-- tick, and the engine holds that signal until the talk ends.
local function woundedRebelWarriorOnTrigger(player, npc, activeQuest)
    if quest:getFlag(activeQuest, 'HoundsDefeated') then
        sendSignal(bahamut.instance.outcomes.SimpleContentMan40201.winSignal)
    end

    player:endEvent()
end

-- A notice lost on the way out leaves the scene seen and the reward unpaid, so
-- Tataru pays it on the next talk, the engine-hook route and this never both holding.
local function tataruFallbackOnTrigger(player, npc, activeQuest)
    payReward(player, activeQuest)
    player:endEvent()
end

quest.sections =
{
    -- The search duty: the companion and the scout spawned by the content script.
    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.EAST_SHROUD] =
        {
            ['Path_Companion'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    player:endEvent()
                end,
            },
            ['Man402_Wounded_Rebel_Warrior'] = { onTrigger = woundedRebelWarriorOnTrigger },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 15 and quest:getFlag(activeQuest, 'RewardSceneSeen')
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Tataru'] = { onTrigger = tataruFallbackOnTrigger },
        },
    },
}

return quest
