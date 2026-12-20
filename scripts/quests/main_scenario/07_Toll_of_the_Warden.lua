-----------------------------------
-- Quest: Toll of the Warden
-- Quest ID: 110015
-- Quest Actor: Man300
-- Wiki: https://bahamut.miraheze.org/wiki/Toll_of_the_Warden
-- Seq 0: Minfilia's pearl and the Waking Sands briefing; the journal sits at phase 5
-- Seq 5: Tataru's accept sends the adventurer to the Peasants Ward; journal phase 0
-- Seq 10: Hedyn at the Consortium's front door
-- Seq 15: Camp Drybone and the Path linkpearl
-- Seq 20: the excavation mesa south and west of the camp
-- Seq 25: Nananoby's briefing inside the mesa
-- Seq 30: stalling both summoning rituals by parley or by force
-- Seq 35: the report to Hedyn and the Ashcrown linkpearl
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN, 'Quest/QuestDirectorMan30001')

quest.flags =
{
    OfficeSceneSeen = 0,
    HedynFollowUpSeen = 1,
    AmaljaaIntroduced = 2,
    IxalIntroduced = 3,
    AmaljaaSettled = 4,
    IxalSettled = 5,
    ParleyUnlockShown = 6,
    ParleyTutorialSeen = 7,
    ParleyWinSeen = 8,
    RewardSceneSeen = 9,
    BriefingSeen = 10,
}

quest.counters =
{
    -- Quest parameter 2: the client swaps journal row 209 for 266 at phase 15 when it is 5.
    drybonePearl = 0,
}

quest.rewards =
{
    -- 19000 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/
    -- derived/quest-exp-rewards.csv:16 and 90000 gil per the client's
    -- quest_new_reward.csv row 110015; retail prints both and the Ashcrown linkpearl
    -- (6OEydPWGAUo 00:09:42, wtkXBlE8Qxs 00:02:05).
    ['completion:event'] = { exp = 19000, gil = 90000, npcLinkshells = { bahamut.npcLinkshell.ASHCROWN_CONSORTIUM } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.TOGETHER_WE_STAND)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 35
end

quest.contentAreas =
{
    mesa =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man30001',
        content = 'SimpleContentMan30001',
        contentZoneId = bahamut.zone.EASTERN_THANALAN,
        from = 'currentArea',
    },
}

local textId = bahamut.questText.tollOfTheWarden

-- The Sands entry point, shared by its private copies.
local sandsEntry = { x = -205.250, y = 0.000, z = -160.000, rot = 1.550 }
-- The Peasants Ward entry; both ward copies land here.
local wardEntry = { x = -200.970, y = 0.015, z = -160.019, rot = 1.575 }

-- The Gridania archway template's own ward exit point (MarketEntrance.lua MARKETWARD_EXIT).
local wardExitLanding = { x = -180.000, y = 22.000, z = -1408.000, rot = 1.500 }

-- 51050 "Target [$E8(2)] and select Parley from the interaction menu."
local parleyTargetMessageId = 51050

-- The Sands is zone 181 PrivateAreaMasterPast: level 12 before the briefing,
-- level 11 (Together We Stand's) after. Speakers per Mirke Menagerie's tags.
local sandsBriefingChatter =
{
    [bahamut.enpcClass.SERANELIEN] = 'processEvent000_3',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent000_4',
    [bahamut.enpcClass.NENEKANI] = 'processEvent000_5',
    [bahamut.enpcClass.GODFREY] = 'processEvent000_6',
    [bahamut.enpcClass.FENANA] = 'processEvent000_7',
    [bahamut.enpcClass.NONORU] = 'processEvent000_8',
}

-- Godfrey's, Seranelien's and Nonoru's 005_x lines are Mirke's "???" tags,
-- the three left over once Fenana, Nenekani and Sahja Zhwan are matched.
local sandsDepartureChatter =
{
    [bahamut.enpcClass.GODFREY] = 'processEvent005_2',
    [bahamut.enpcClass.FENANA] = 'processEvent005_3',
    [bahamut.enpcClass.NENEKANI] = 'processEvent005_4',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent005_5',
    [bahamut.enpcClass.SERANELIEN] = 'processEvent005_6',
    [bahamut.enpcClass.NONORU] = 'processEvent005_7',
}

-- Retail also has Lanxio speak 020_4 before Hedyn's scene (UH2BGX1SBds
-- 00:05:15.200); this phase keeps the five 010_x speakers only.
local wardArrivalChatter =
{
    [bahamut.enpcClass.MEMEZOFU] = 'processEvent010_2',
    [bahamut.enpcClass.YOYOKA] = 'processEvent010_3',
    [bahamut.enpcClass.CENMIN] = 'processEvent010_4',
    [bahamut.enpcClass.CLIAUX] = 'processEvent010_5',
    [bahamut.enpcClass.MAUCOLYN] = 'processEvent010_6',
}

-- Retail answers the 010_x lines after the reception scene too (gbR_gRnxZj4
-- 00:01:16.967-00:03:56.967, one run).
local wardBriefedChatter =
{
    [bahamut.enpcClass.MEMEZOFU] = 'processEvent010_2',
    [bahamut.enpcClass.YOYOKA] = 'processEvent010_3',
    [bahamut.enpcClass.CENMIN] = 'processEvent010_4',
    [bahamut.enpcClass.CLIAUX] = 'processEvent010_5',
    [bahamut.enpcClass.MAUCOLYN] = 'processEvent010_6',
    [bahamut.enpcClass.DILUXIO] = 'processEvent020_3',
    [bahamut.enpcClass.LANXIO] = 'processEvent020_4',
    [bahamut.enpcClass.NYXIA] = 'processEvent020_5',
    [bahamut.enpcClass.GONAXIA] = 'processEvent020_6',
    [bahamut.enpcClass.ZEXIA] = 'processEvent020_7',
    [bahamut.enpcClass.PANNIXIA] = 'processEvent020_8',
    [bahamut.enpcClass.DAXIA] = 'processEvent020_9',
}

-- The 050_3 to 050_7 speakers run a talk motion the client script owns.
local wardReportChatter =
{
    [bahamut.enpcClass.NANANOBY] = 'processEvent050_2',
    [bahamut.enpcClass.MEMEZOFU] = 'processEvent050_3',
    [bahamut.enpcClass.YOYOKA] = 'processEvent050_4',
    [bahamut.enpcClass.CENMIN] = 'processEvent050_5',
    [bahamut.enpcClass.CLIAUX] = 'processEvent050_6',
    [bahamut.enpcClass.MAUCOLYN] = 'processEvent050_7',
    [bahamut.enpcClass.DILUXIO] = 'processEvent050_8',
    [bahamut.enpcClass.LANXIO] = 'processEvent050_9',
    [bahamut.enpcClass.NYXIA] = 'processEvent050_10',
    [bahamut.enpcClass.GONAXIA] = 'processEvent050_11',
    [bahamut.enpcClass.ZEXIA] = 'processEvent050_12',
    [bahamut.enpcClass.PANNIXIA] = 'processEvent050_13',
    [bahamut.enpcClass.DAXIA] = 'processEvent050_14',
}

-- Keyed by journal phase: Prog 0 is journal 5 and Prog 5 is journal 0, and a
-- failed duty keeps Prog 25 or 30 at journal 20.
local chatterByPhase =
{
    [5] = sandsBriefingChatter,
    [0] = sandsDepartureChatter,
    [10] = wardArrivalChatter,
    [15] = wardBriefedChatter,
    [20] = wardBriefedChatter,
    [35] = wardReportChatter,
}

local sandsCrowd =
{
    bahamut.enpcClass.SERANELIEN,
    bahamut.enpcClass.SAHJA_ZHWAN,
    bahamut.enpcClass.NENEKANI,
    bahamut.enpcClass.GODFREY,
    bahamut.enpcClass.FENANA,
    bahamut.enpcClass.NONORU,
}

local wardArrivalCrowd =
{
    bahamut.enpcClass.MEMEZOFU,
    bahamut.enpcClass.YOYOKA,
    bahamut.enpcClass.CENMIN,
    bahamut.enpcClass.CLIAUX,
    bahamut.enpcClass.MAUCOLYN,
}

local wardBriefedCrowd =
{
    bahamut.enpcClass.MEMEZOFU,
    bahamut.enpcClass.YOYOKA,
    bahamut.enpcClass.CENMIN,
    bahamut.enpcClass.CLIAUX,
    bahamut.enpcClass.MAUCOLYN,
    bahamut.enpcClass.DILUXIO,
    bahamut.enpcClass.LANXIO,
    bahamut.enpcClass.NYXIA,
    bahamut.enpcClass.GONAXIA,
    bahamut.enpcClass.ZEXIA,
    bahamut.enpcClass.PANNIXIA,
    bahamut.enpcClass.DAXIA,
}

local wardReportCrowd =
{
    bahamut.enpcClass.NANANOBY,
    bahamut.enpcClass.MEMEZOFU,
    bahamut.enpcClass.YOYOKA,
    bahamut.enpcClass.CENMIN,
    bahamut.enpcClass.CLIAUX,
    bahamut.enpcClass.MAUCOLYN,
    bahamut.enpcClass.DILUXIO,
    bahamut.enpcClass.LANXIO,
    bahamut.enpcClass.NYXIA,
    bahamut.enpcClass.GONAXIA,
    bahamut.enpcClass.ZEXIA,
    bahamut.enpcClass.PANNIXIA,
    bahamut.enpcClass.DAXIA,
}

local wardDoors =
{
    bahamut.enpcClass.SANDS_EXIT_DOOR,
    bahamut.enpcClass.OFFICE_WEST_DOOR,
    bahamut.enpcClass.OFFICE_EAST_DOOR,
}

local mesaSylphTalk =
{
    [25] = { [bahamut.enpcClass.ALMXIO] = 'processEvent030_2', [bahamut.enpcClass.ZOXIO] = 'processEvent030_3' },
    [30] = { [bahamut.enpcClass.ALMXIO] = 'processEvent040_3', [bahamut.enpcClass.ZOXIO] = 'processEvent040_4' },
}

-- Below level 30 the Sands answers its own defaults and the doors stay move rows.
local isLevelMet = quest:levelGate()

local function isOfficeSceneSeen(player, prog, activeQuest)
    return quest:meetsLevelRequirement(player) and quest:getFlag(activeQuest, 'OfficeSceneSeen')
end

local function isOfficeSceneUnseen(player, prog, activeQuest)
    return quest:meetsLevelRequirement(player) and not quest:getFlag(activeQuest, 'OfficeSceneSeen')
end

local isInWakingSands = quest:inZone(bahamut.zone.MERCHANTS_WARD)
local isOutOfWakingSands = quest:outOfZone(bahamut.zone.MERCHANTS_WARD)

-- The archway class also spawns inside the Ul'dah market (zone 180); only the
-- city archway routes here, a closed gate hands the push to the ward menu.
local isInUldah = quest:inZone(bahamut.zone.ULDAH)

local function isUldahArchwayOffered(player)
    return isLevelMet(player) and isInUldah(player)
end

local function isDrybonePearlUnrung(player, prog, activeQuest)
    return activeQuest:getCounter(quest.counters.drybonePearl) ~= 5
end

-- A holder without Teleport leaves by the exit, and the office doors reach
-- the reception room after pE20.
local function appendWardDoors(enpcs)
    for _, enpc in ipairs(wardDoors) do
        enpcs[#enpcs + 1] = { enpc = enpc, icon = bahamut.questIcon.NONE, talk = false, push = true }
    end

    return enpcs
end

quest.phases =
{
    [5] =
    {
        -- The engine-hook route answers only the classes a phase declares, so every
        -- speaker needs a row.
        enpcs = quest:appendEnpcs(
            {
                -- talk stays true below level 30 so the topic reselect stays
                -- reachable; onTalk itself gates the Man300 branch on the level.
                { enpc = bahamut.enpcClass.TATARU,           icon = bahamut.questIcon.MAP,  talk = true,  when = isOfficeSceneSeen },
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.HIDE, talk = false, push = true,                  when = isOfficeSceneUnseen },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.MARKET_ENTRANCE,  icon = bahamut.questIcon.HIDE, talk = false, push = isUldahArchwayOffered, when = isLevelMet },
            }, sandsCrowd, { talk = isLevelMet }),

        -- The client ships no 110015 holder marker, so these are the sibling
        -- quests' rows reused as full-map pins (journal markers do not reach
        -- the minimap).
        markers =
        {
            {
                marker = bahamut.journalMarker.fadeToWhite.MINFILIA,
                when = function(player, prog, activeQuest)
                    return isInWakingSands(player) and isOfficeSceneUnseen(player, prog, activeQuest)
                end,
            },
            {
                marker = bahamut.journalMarker.fadeToWhite.TATARU,
                when = function(player, prog, activeQuest)
                    return isInWakingSands(player) and isOfficeSceneSeen(player, prog, activeQuest)
                end,
            },
            {
                marker = bahamut.journalMarker.togetherWeStand.MARKET_ENTRANCE,
                when = function(player)
                    return isLevelMet(player) and isOutOfWakingSands(player)
                end,
            },
        },
    },

    [0] =
    {
        enpcs = quest:appendEnpcs(
            {
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.MARKET_ENTRANCE,  icon = bahamut.questIcon.NONE, talk = false, push = isInUldah },
            }, sandsCrowd, {}),

        markers = { bahamut.journalMarker.tollOfTheWarden.MARKET_ENTRANCE },
    },

    [10] =
    {
        enpcs = appendWardDoors(quest:appendEnpcs(
            {
                { enpc = bahamut.enpcClass.HEDYN, icon = bahamut.questIcon.MAP },
            }, wardArrivalCrowd, {})),

        markers = { bahamut.journalMarker.tollOfTheWarden.HEDYN },
    },

    -- Hedyn's follow-up talk carries no icon.
    [15] =
    {
        enpcs = appendWardDoors(quest:appendEnpcs(
            {
                bahamut.enpcClass.HEDYN,
                { enpc = bahamut.enpcClass.DRYBONE_PEARL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = isDrybonePearlUnrung, when = isDrybonePearlUnrung },
            }, wardBriefedCrowd, {})),

        markers =
        {
            { marker = bahamut.journalMarker.tollOfTheWarden.CAMP_DRYBONE, when = isDrybonePearlUnrung },
        },
    },

    -- The mesa trigger spawns on class 1090178, the conjurers' guild trigger
    -- class, so it reads through that pin; onPush tests the zone.
    [20] =
    {
        enpcs = appendWardDoors(quest:appendEnpcs(
            {
                bahamut.enpcClass.HEDYN,
                { enpc = bahamut.enpcClass.CNJ_GUILD_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            }, wardBriefedCrowd, {})),

        markers = { bahamut.journalMarker.tollOfTheWarden.MESA_ENTRANCE },
    },

    [25] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.NANANOBY,        icon = bahamut.questIcon.HIDE },
            { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.tollOfTheWarden.NANANOBY },
    },

    [30] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
        },
    },

    [35] =
    {
        enpcs = appendWardDoors(quest:appendEnpcs(
            {
                { enpc = bahamut.enpcClass.HEDYN, icon = bahamut.questIcon.PLATE },
            }, wardReportCrowd, {})),

        markers = { bahamut.journalMarker.tollOfTheWarden.HEDYN_REPORT },
    },
}

quest.onStart = function(player, activeQuest)
    player:endEvent()
    local result = quest:transition(player,
        {
            milestone = 'quest:start',
            prog = { from = quest:getProg(player), to = 0 },
            -- Client row 110015 matches journal phases by equality.
            journal = { phase = 5 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    -- Minfilia's call (man300 row 1) arms once per grant and never advances.
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
end

-- The archway puts an unset Prog 0 holder in level 12. The first west-door
-- push at level 30 there plays Minfilia's briefing and flips to level 11;
-- pushes in level 11 only walk in.
local function officeWestDoorOnPush(player, activeQuest, sequence)
    -- The door class asks the client's own move question before it moves anyone,
    -- and this route answers ahead of the door template, so the ask is replayed
    -- here. A declined ask closes the window where the player stands.
    if not quest:askDoorMove(player) then
        return
    end

    if sequence == 0 and isLevelMet(player) and not quest:getFlag(activeQuest, 'OfficeSceneSeen') then
        quest:delegate(player, activeQuest, 'processEvent000')
        -- This saved flag does not change Prog.
        quest:setFlag(activeQuest, 'OfficeSceneSeen', true)
        player:endEvent()
        -- The level-11 spawn overlay reads Tataru's MAP, so refresh before the flip;
        -- a same-copy walk-in has no later refresh.
        bahamut.quest.refreshENpcs(activeQuest)
        local area = player:getPrivateArea()
        if area ~= nil and area.type == 12 then
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 11, -141.0, 1, -160, 1.57)
        else
            getWorldManager():warpToPosition(player, -141.0, 1, -160, 1.57)
        end

        return
    end

    player:endEvent()
    -- Together We Stand's office point. The ward hall's office floor is 1.5, the
    -- Sands' 1.2 (client layouts prv_f0_mlt01 and prv_w0_mlt01).
    local officeY = player:getZoneId() == bahamut.zone.PEASANTS_WARD and 1.5 or 1.2
    getWorldManager():warpToPosition(player, -126.2, officeY, -160, 1.6)
end

-- Camp Drybone: the companion's pearl glows on arrival and the journal
-- turns to row 266 (quest parameter 2 = 5); the Prog holds at 15.
local function dryboneTriggerOnPush(player, activeQuest)
    activeQuest:setCounter(quest.counters.drybonePearl, 5)
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
    -- setCounter sends no journal packet; the phase write prints the update line.
    activeQuest:nextPhase(15)
    player:endEvent()
    activeQuest:updateENpcs()
end

-- A failed-duty retry keeps its Prog, skips the cave-mouth scene, and restores the duty row.
local function startMesaDuty(player, activeQuest, sequence)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 then
        player:endEvent()
        return
    end

    if sequence == 20 then
        -- The companion tuple rides pE20 to pE60; pE30 and pE50 take one trailing value.
        -- pE30 returns nothing; its trailing false keeps the after-warp fade-in.
        quest:delegateCompanion(player, activeQuest, 'pE30', false)
        player:endEvent()
        if quest:advanceTo(player, 25, 'mesa:duty') ~= 'applied' then
            return
        end
    else
        player:endEvent()
        activeQuest:nextPhase(sequence)
    end

    quest:enterContent(player, 'mesa', { x = 1001.755, y = 252.750, z = -280.197, rot = 1.010 })
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.MARKET_ENTRANCE then
        player:endEvent()
        local level = (sequence == 0 and not quest:getFlag(activeQuest, 'OfficeSceneSeen')) and 12 or 11
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', level, 15, sandsEntry.x, sandsEntry.y, sandsEntry.z, sandsEntry.rot, bahamut.zone.MERCHANTS_WARD)
        return
    elseif classId == bahamut.enpcClass.SANDS_EXIT_DOOR then
        if not quest:askDoorMove(player) then
            return
        end

        player:endEvent()
        if player:getZoneId() == bahamut.zone.PEASANTS_WARD then
            getWorldManager():changeZone(player, nil, 0, 15, wardExitLanding.x, wardExitLanding.y, wardExitLanding.z, wardExitLanding.rot, bahamut.zone.GRIDANIA_206)
        else
            bahamut.teleport.to(player, bahamut.teleport.id.ULDAH_MERCHANTS_WARD_EXIT, bahamut.spawn.NO_ANIM)
        end

        return
    elseif classId == bahamut.enpcClass.OFFICE_WEST_DOOR then
        officeWestDoorOnPush(player, activeQuest, sequence)
        return
    elseif classId == bahamut.enpcClass.OFFICE_EAST_DOOR then
        if not quest:askDoorMove(player) then
            return
        end

        player:endEvent()
        getWorldManager():warpToPosition(player, -142.75, 1, -160, -1.6)
        return
    elseif classId == bahamut.enpcClass.DRYBONE_PEARL_TRIGGER and sequence == 15 and
        activeQuest:getCounter(quest.counters.drybonePearl) ~= 5 then
        dryboneTriggerOnPush(player, activeQuest)
        return
    elseif classId == bahamut.enpcClass.CNJ_GUILD_TRIGGER and
        player:getZoneId() == bahamut.zone.EASTERN_THANALAN and activeQuest:getPhase() == 20 then
        -- Class 1090178 also spawns in the Gridania guild and at Camp Nine Ivies,
        -- so only the mesa's own trigger opens the duty.
        startMesaDuty(player, activeQuest, sequence)
        return
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Tataru takes the answer inside pEStart; the decline line plays in the scene.
local function tataruAcceptOnTalk(player, activeQuest)
    -- pEStart reads the nickname as text parameter 1 (man300 row 293) and 005_8
    -- takes the same pair. Parameter 2 is unidentified; the personality is a guess.
    if quest:delegateCompanionTopic(player, activeQuest, 'pEStart') == 1 then
        player:endEvent()
        local result = quest:transition(player,
            {
                milestone = 'solar:accept',
                prog = { from = 0, to = 5 },
                journal = { phase = 0 },
                cause = 'coroutineComplete',
            })
        if result == 'applied' then
            bahamut.quest.refreshENpcs(player:getQuest(quest.questId))
        end

        return true
    end

    return false
end

-- Hedyn follows up once (man300 298-300), then repeats 301-303, the only form from journal 20.
-- Mirke's tags and an era wiki name Shanga Meshanga; the one retail capture tags Hedyn
-- (3h17MbkTAPA 00:06:35, 00:06:40).
local function hedynFollowUpOnTalk(player, activeQuest, phase)
    if phase == 20 or quest:getFlag(activeQuest, 'HedynFollowUpSeen') then
        quest:delegate(player, activeQuest, 'processEvent022_1')
    else
        quest:delegate(player, activeQuest, 'processEvent020_2')
        quest:setFlag(activeQuest, 'HedynFollowUpSeen', true)
    end
end

local function hedynBriefingOnTalk(player, activeQuest)
    quest:delegateCompanion(player, activeQuest, 'pE20')
    player:endEvent()
    quest:advanceTo(player, 15, 'consortium:briefed')
    getWorldManager():warpToPosition(player, -143.258, 1.015, -160.029, -1.599)
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local phase = activeQuest:getPhase()
    local classId = npc:getActorClassId()

    if sequence == 0 and classId == bahamut.enpcClass.TATARU then
        if not isLevelMet(player) then
            -- The level gate leaves this talk unanswered.
        elseif isOfficeSceneSeen(player, sequence, activeQuest) then
            if tataruAcceptOnTalk(player, activeQuest) then
                return
            end
        else
            quest:delegate(player, activeQuest, 'processEvent000_2')
        end
    elseif sequence == 5 and classId == bahamut.enpcClass.TATARU then
        quest:delegateCompanionTopic(player, activeQuest, 'processEvent005_8')
    elseif sequence == 10 and classId == bahamut.enpcClass.HEDYN then
        hedynBriefingOnTalk(player, activeQuest)
        return
    elseif (phase == 15 or phase == 20) and classId == bahamut.enpcClass.HEDYN then
        hedynFollowUpOnTalk(player, activeQuest, phase)
    else
        quest:delegateChatter(player, activeQuest, classId, chatterByPhase[phase])
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

quest.isTalkTopicOffered = function(player, activeQuest, npc)
    return npc:getActorClassId() ~= bahamut.enpcClass.TATARU or
        quest:getProg(player) ~= 0 or isLevelMet(player)
end

quest.isPeasantsWardOffered = function(player)
    if player:hasCompletedQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN) then
        return true
    end

    return player:hasQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN) and quest:getProg(player) >= 5
end

quest.onPeasantsWardEntry = function(player)
    local completed = player:hasCompletedQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN)
    if not completed and activeQuest == nil then
        return false
    end

    local sequence = completed and 35 or quest:getProg(player)
    if sequence < 5 then
        return false
    end

    if not completed and sequence == 5 then
        quest:delegate(player, activeQuest, 'processEvent010')
        player:endEvent()
        if quest:advanceTo(player, 10, 'ward:enter') ~= 'applied' then
            return true
        end

        sequence = 10
    end

    -- Nananoby waits at the door only in the level-2 report copy.
    getWorldManager():changeZone(player,
        'PrivateAreaMasterPast',
        (completed or sequence >= 35) and 2 or 1,
        15,
        wardEntry.x,
        wardEntry.y,
        wardEntry.z,
        wardEntry.rot,
        bahamut.zone.PEASANTS_WARD)
    return true
end

-- The companion's Drybone call, one row per pack position: 532 + position. Row
-- 539 carries a time-of-day macro and no enum pin, so the pack is arithmetic off 533.
local function getDrybonePearlTextId(player)
    -- The companion's nine-row packs are addressed by personality position. Retail's
    -- Roegadyn male (7) reads position 8 (UH2BGX1SBds 00:07:57.080) and its Miqo'te
    -- female (8) position 7 (pwZtrzwEMVY 00:03:44.767).
    return textId.ARRIVED_DRYBONE_EARLY_SO_THOUGHT + bahamut.companion.packPosition(player:getSNpcPersonality()) - 1
end

-- Hand written rather than declared: the read quest.npcLsFlow synthesizes is
-- gated on linkshell 1, and the Path of the Twelve is its own linkshell row.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    local advanced = false
    if from == bahamut.npcLinkshell.PATH_OF_THE_TWELVE then
        local sequence = quest:getProg(player)
        if sequence == 0 then
            -- man300 row 1 (no quest_text pin) reads the companion's nickname as string parameter 1.
            player:sendGameMessageLocalizedDisplayName(activeQuest, 1,
                bahamut.messageType.NPC_LINKSHELL, bahamut.displayName.MINFILIA, player:getSNpcNickname())
            activeQuest:endOfNpcLsMsgs()
        elseif sequence == 15 and activeQuest:getCounter(quest.counters.drybonePearl) == 5 then
            player:sendGameMessageCustomSender(activeQuest, getDrybonePearlTextId(player),
                bahamut.messageType.NPC_LINKSHELL, player:getSNpcNickname())
            activeQuest:endOfNpcLsMsgs()
            advanced = quest:advanceTo(player, 20, 'linkshell:mesa') == 'applied'
        end
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

-- Journal parameter 1 is quest parameter 2, which picks row 209 or 266 at phase 15.
-- Parameter 6 is the companion's nickname that rows 209 and 210 read.
quest.getJournalInformation = function(player, activeQuest)
    return activeQuest:getCounter(quest.counters.drybonePearl), 0, 0, 0, 0, player:getSNpcNickname()
end

-- Every park can outlive its handle, so each waiter step resolves the quest
-- again and stops unless the mesa duty is still the live phase.
local function refreshDutyQuest(player)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN)
    local sequence = quest:getProg(player)
    if activeQuest == nil or (sequence ~= 25 and sequence ~= 30) then
        return nil
    end

    return activeQuest
end

-- NegotiationCommand raises one name per outcome; the settle flag names the tribe.
local parleyWonSignal = 'parley:won'

-- Every park holds the settle signal, so a settle raise always finds it. While
-- a tribe is open it also holds the Parley win, whichever shaman is beaten first.
local function waitForDutySignal(activeQuest)
    local winSignal = bahamut.instance.outcomes.SimpleContentMan30001.winSignal
    if not quest:getFlag(activeQuest, 'AmaljaaSettled') or not quest:getFlag(activeQuest, 'IxalSettled') then
        return waitForSignalOr(winSignal, parleyWonSignal)
    end

    return waitForSignal(winSignal)
end

-- Captures show man30040 within 15 s of entry, then the journal moves (AWFs4RDjIfA 00:02:34 to
-- 00:03:10, e5ZWDewSwJo 00:00:15 to 00:00:35); playing it on landing is a calibration. This
-- coroutine parks again and cannot advance, so it only marks the scene seen and the content
-- tick moves the Prog.
local function playBriefing(player)
    local activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    quest:delegateCompanion(player, activeQuest, 'pE40')
    activeQuest = refreshDutyQuest(player)
    if activeQuest ~= nil then
        quest:setFlag(activeQuest, 'BriefingSeen', true)
    end
end

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN)
    if activeQuest == nil then
        return
    end

    -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
    dismissNowLoadingVeil(player, activeQuest)
    if quest:getProg(player) == 25 then
        playBriefing(player)
    end

    player:endEvent()

    activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    while true do
        local fired = waitForDutySignal(activeQuest)
        activeQuest = refreshDutyQuest(player)
        if activeQuest == nil then
            return
        end

        if fired == parleyWonSignal then
            -- The Parley handler set the settle flag before the signal; the
            -- stood-down shaman's talk route follows the flag.
            activeQuest:updateENpcs()
        else
            kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
            activeQuest = refreshDutyQuest(player)
            if activeQuest == nil then
                return
            end

            -- The client's cutReplay row 11001506 carries 10 as its sixth placeholder.
            quest:delegateCompanion(player, activeQuest, 'pE50', 10)
            activeQuest = refreshDutyQuest(player)
            if activeQuest == nil then
                return
            end

            local result = quest:transition(player,
                {
                    milestone = 'tribes:settled',
                    prog = { from = 30, to = 35 },
                    journal = { phase = 35 },
                    cause = 'coroutineComplete',
                })
            if result ~= 'applied' then
                return
            end

            activeQuest:updateENpcs()
            -- A clock that expired during the run already sent the unbind line.
            if quest:getCharVar(player, 'DutyExpired') ~= 1 then
                player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
            end

            player:endEvent()
            player:getZone():contentFinished()
            -- man30050 fades in after a warp.
            getWorldManager():changeZone(player, nil, 0, 15, 1034.830, 251.660, -269.040, -2.860, bahamut.zone.EASTERN_THANALAN)
            return
        end
    end
end

-- After the briefing, Nananoby repeats instruction rows 68-70.
local function nananobyOnTrigger(player, npc, activeQuest)
    local sequence = quest:getProg(player)
    if sequence == 25 and not quest:getFlag(activeQuest, 'BriefingSeen') then
        quest:delegateCompanion(player, activeQuest, 'pE40')
        player:endEvent()
        activeQuest = refreshDutyQuest(player)
        if activeQuest == nil then
            return
        end

        if quest:advanceTo(player, 30, 'nananoby:briefed') ~= 'applied' then
            activeQuest:updateENpcs()
        end

        return
    elseif sequence == 25 or sequence == 30 then
        quest:delegate(player, activeQuest, 'processEvent040_2')
    end

    player:endEvent()
end

local function mesaSylphOnTrigger(player, npc, activeQuest)
    local talk = mesaSylphTalk[quest:getProg(player)]
    local eventName = talk and talk[npc:getActorClassId()]
    if eventName ~= nil then
        quest:delegate(player, activeQuest, eventName)
    end

    player:endEvent()
end

-- No capture shows the companion answering a talk at the mesa; it repeats its
-- man30040 line, the nine-line pack 426 by personality, and never moves the journal.
local function pathCompanionOnTrigger(player, npc, activeQuest)
    player:sendGameMessage(npc,
        textId.DOES_APPEAR_EITHER_SIDE_WILLING + bahamut.companion.packPosition(player:getSNpcPersonality()) - 1,
        bahamut.messageType.SYSTEM)
    player:endEvent()
end

-- Rows 5001 and 5101 of xtx/negotiationTable both read "Toll of the Warden";
-- their per-opponent selection is server policy.
-- Topics use the xtx/negotiationItem rows shown in the retail logs.
local shamans =
{
    [bahamut.enpcClass.ABLE_BODIED_AMALJAA] =
    {
        uniqueId = 'Man300_Able_Bodied_Amaljaa',
        tribe = 'amaljaa',
        displayNameId = bahamut.displayName.ABLE_BODIED_AMALJAA,
        introducedFlag = 'AmaljaaIntroduced',
        settledFlag = 'AmaljaaSettled',
        negotiationRow = 5101,
        topics =
        {
            bahamut.parley.topic.PUGILISTS,
            bahamut.parley.topic.LANCERS,
            bahamut.parley.topic.THAUMATURGES,
            bahamut.parley.topic.ARCHERS,
            bahamut.parley.topic.CONJURERS,
            bahamut.parley.topic.FIRE_CRYSTAL,
            bahamut.parley.topic.CROSS_PEIN_HAMMER_ACCIDENT,
            bahamut.parley.topic.RING_OF_A_DOMING_HAMMER,
            bahamut.parley.topic.AMALJAA_HORRORS,
        },
    },
    [bahamut.enpcClass.LOYAL_IXAL] =
    {
        uniqueId = 'Man300_Loyal_Ixal',
        tribe = 'ixal',
        displayNameId = bahamut.displayName.LOYAL_IXAL,
        introducedFlag = 'IxalIntroduced',
        settledFlag = 'IxalSettled',
        negotiationRow = 5001,
        topics =
        {
            bahamut.parley.topic.GLADIATORS,
            bahamut.parley.topic.ARCHERS,
            bahamut.parley.topic.PUGILISTS,
            bahamut.parley.topic.CONJURERS,
            bahamut.parley.topic.WIND_CRYSTAL,
            bahamut.parley.topic.CURSED_GLADIUS,
            bahamut.parley.topic.MYSTERIOUS_SQUARE_SHIELD,
            bahamut.parley.topic.SECRET_COTTON_FIELD,
            bahamut.parley.topic.HATCHET_FORGOTTEN_IN_FOREST,
            bahamut.parley.topic.BLOOD_STAINED_WEATHERED_SAW,
            bahamut.parley.topic.IXALI_ATROCITIES,
        },
    },
}

-- The first talk at Prog 30 opens Parley with that shaman; only the first unlock
-- of a run also names the interaction menu (3l4jUBMLSxE 00:08:30, Y_rJ4M19Bds 00:12:40).
local function shamanOnTrigger(player, npc, activeQuest)
    local shaman = shamans[npc:getActorClassId()]
    if shaman ~= nil and quest:getProg(player) == 30 then
        if quest:getFlag(activeQuest, shaman.settledFlag) then
            player:sendGameMessage(player, getWorldMaster(), bahamut.parley.message.UNABLE_TO_PARLEY,
                bahamut.messageType.SYSTEM, 0, 0, npc)
        elseif not quest:getFlag(activeQuest, shaman.introducedFlag) then
            -- 51034 "You may now parley with [$E8(2)] as part of [$E8(1)]."
            player:sendGameMessage(getWorldMaster(), 51034, bahamut.messageType.SYSTEM,
                bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN, shaman.displayNameId)
            if not quest:getFlag(activeQuest, 'ParleyUnlockShown') then
                player:sendGameMessage(getWorldMaster(), parleyTargetMessageId, bahamut.messageType.SYSTEM, 0, shaman.displayNameId)
                quest:setFlag(activeQuest, 'ParleyUnlockShown', true)
            end

            quest:setFlag(activeQuest, shaman.introducedFlag, true)
        else
            player:sendGameMessage(getWorldMaster(), parleyTargetMessageId, bahamut.messageType.SYSTEM, 0, shaman.displayNameId)
        end
    end

    player:endEvent()
end

for _, shaman in pairs(shamans) do
    bahamut.parley.register(shaman.uniqueId,
        {
            tribe = shaman.tribe,
            negotiationRow = shaman.negotiationRow,
            displayNameId = shaman.displayNameId,
            topics = shaman.topics,
            canParley = function(player)
                if not player:hasQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN) or quest:getProg(player) ~= 30 then
                    return false
                end

                local area = player:getPrivateArea()
                return area ~= nil and area.name == quest.contentAreas.mesa.content and
                    quest:getFlag(player, shaman.introducedFlag) and
                    not quest:getFlag(player, shaman.settledFlag)
            end,
            -- Tutorial rows 40421-40426 play on the first game of this quest's run.
            shouldShowTutorial = function(player)
                return quest:setFlag(player, 'ParleyTutorialSeen', true)
            end,
            -- The tutorial's closing row 40427 plays with the first win of the duty run.
            shouldShowWinTutorial = function(player)
                return quest:setFlag(player, 'ParleyWinSeen', true)
            end,
            onGameStarted = function(player)
                quest:setCharVar(player, 'ParleyInProgress', 1)
            end,
            onGameEnded = function(player, outcome)
                quest:setCharVar(player, 'ParleyInProgress', 0)
                if outcome == 'won' then
                    quest:setFlag(player, shaman.settledFlag, true)
                    -- 51002 prints the tribe-wide "have" form for 4000505 and 4000508.
                    player:sendGameMessage(getWorldMaster(), 51002, bahamut.messageType.SYSTEM, shaman.displayNameId, 2)
                end
            end,
        })
end

-- sqrwa goes before the completion, which clears the handle a queued
-- delegate carries; neither caller runs under a recorded completion.
local function payReward(player, activeQuest)
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = 35, to = 36 },
            journal = { phase = 35 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        -- Man304's accept plays inside Hedyn's pES and its offer pearl rides this grant, so the
        -- payout hands the story on silently (3U0k13DObZg 00:00:05 shows no add line).
        quest:completeAndStartSequel(player, bahamut.quest.mainScenario.FOREVER_TAKEN, true)
    end
end

-- man30060 fades in only after a warp, so the report rides the after-warp
-- director out to Gridania and quest.onNotice pays as it lands.
local function hedynReportOnFinish(player, npc, activeQuest)
    quest:setFlag(activeQuest, 'RewardSceneSeen', true)
    player:endEvent()
    -- The warp leaves zone 161, so the notice director is minted where it lands.
    quest:kickNoticeDirector(player, { zoneId = bahamut.zone.GRIDANIA_206 })
    getWorldManager():changeZone(player, nil, 0, 15, wardExitLanding.x, wardExitLanding.y, wardExitLanding.z, wardExitLanding.rot, bahamut.zone.GRIDANIA_206)
end

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onNotice = function(player, activeQuest, target)
    if quest:getProg(player) == 35 and quest:getFlag(activeQuest, 'RewardSceneSeen') then
        dismissNowLoadingVeil(player, activeQuest)
        -- The veil lift can park the coroutine, so resolve the quest again.
        activeQuest = player:getQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN)
        if activeQuest ~= nil then
            payReward(player, activeQuest)
        end
    end

    player:endEvent()
end

local function hedynFallbackOnTrigger(player, npc, activeQuest)
    payReward(player, activeQuest)
    player:endEvent()
end

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 25 or prog == 30
        end,

        [bahamut.zone.EASTERN_THANALAN] =
        {
            ['Man300_Nananoby'] = { onTrigger = nananobyOnTrigger },
            ['Man300_Almxio'] = { onTrigger = mesaSylphOnTrigger },
            ['Man300_Zoxio'] = { onTrigger = mesaSylphOnTrigger },
            ['Man300_Able_Bodied_Amaljaa'] = { onTrigger = shamanOnTrigger },
            ['Man300_Loyal_Ixal'] = { onTrigger = shamanOnTrigger },
            ['Path_Companion'] = { onTrigger = pathCompanionOnTrigger },
        },
    },

    -- Hedyn takes the report inside the level-2 copy of the Peasants Ward.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 35 and not quest:getFlag(activeQuest, 'RewardSceneSeen')
        end,

        [bahamut.zone.PEASANTS_WARD] =
        {
            ['Man300_Pw2_Hedyn'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    return quest:progressEvent('pE60',
                        player:getSNpcNickname(), player:getSNpcSkin(),
                        player:getSNpcPersonality(), player:getSNpcCoordinate(),
                        player:getInitialTown())
                end,
            },

            onFinish =
            {
                ['pE60'] = hedynReportOnFinish,
            },
        },
    },

    -- A notice lost on the way out leaves the scene seen and the reward
    -- unpaid; Hedyn pays it on the next talk, the two checks never both holding.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 35 and quest:getFlag(activeQuest, 'RewardSceneSeen')
        end,

        [bahamut.zone.PEASANTS_WARD] =
        {
            ['Man300_Pw2_Hedyn'] = { onTrigger = hedynFallbackOnTrigger },
        },
    },
}

return quest
