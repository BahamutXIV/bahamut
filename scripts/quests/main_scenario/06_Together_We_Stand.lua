-----------------------------------
-- Quest: Together We Stand
-- Quest ID: 110014
-- Quest Actor: Man206
-- Wiki: https://bahamut.miraheze.org/wiki/Together_We_Stand
-- Seq 0: Minfilia's plea at the Waking Sands
-- Seq 5: the linkpearl farewell to the Path companion
-- Seq 10: the Gridania rendezvous
-- Seq 15: the sylphs' plea at Camp Nine Ivies
-- Seq 20: the stealth escort through Moonspore Grove
-- Seq 25: carrying the podling back to Flaxio
-- Seq 30: report back to Tataru and receive the reward
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.TOGETHER_WE_STAND, 'Quest/QuestDirectorMan20601')

quest.flags =
{
    CarryingPodling = 0,
    GroveSceneSeen = 1,
    NineIviesSceneSeen = 2,
    OfficeSceneSeen = 3,
    RewardSceneSeen = 4,
}

quest.rewards =
{
    -- 11000 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/
    -- derived/quest-exp-rewards.csv row 110014, and 60000 gil per the client's
    -- quest_new_reward.csv row 110014. The retail completion log reads the
    -- same figure (nhfoZG5x9t4).
    ['completion:event'] = { exp = 11000, gil = 60000 },
}

-- The client offers this quest inside man20601 and Fade to White's turn-in
-- grants it, so no offer ever consults this; it is kept truthful anyway.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.FADE_TO_WHITE)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 30
end

quest.contentAreas =
{
    grove =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man20601',
        content = 'SimpleContentMan20601',
        contentZoneId = bahamut.zone.EAST_SHROUD,
        from = 'currentArea',
    },
}

local textId = bahamut.questText.togetherWeStand

-- This quest's Waking Sands is the zone 181 PrivateAreaMasterPast level 11
-- copy, rows 1441-1459 of sql/actor_spawn_locations.sql; a route whose speaker
-- has no Man206_Ws_* row there is dropped.
-- Godfrey's and Fenana's bindings rest on one unverified header comment, so
-- they are one claim.
local sandsCrowdEarlyChatter =
{
    [bahamut.enpcClass.TATARU] = 'processEvent000_2',
    [bahamut.enpcClass.SERANELIEN] = 'processEvent000_3',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent000_4',
    [bahamut.enpcClass.NENEKANI] = 'processEvent000_5',
    [bahamut.enpcClass.GODFREY] = 'processEvent000_6',
    [bahamut.enpcClass.FENANA] = 'processEvent000_7',
    [bahamut.enpcClass.NONORU] = 'processEvent000_8',
    [bahamut.enpcClass.ALMXIO] = 'processEvent000_9',
    [bahamut.enpcClass.ZOXIO] = 'processEvent000_10',
    [bahamut.enpcClass.DILUXIO] = 'processEvent000_11',
}

-- Nenekani and the three sylphs have no 001_x slot and keep their 000_x line.
-- 001_8 to 001_11 are dropped, their speakers having no level-11 spawn row.
local companionWaitChatter =
{
    [bahamut.enpcClass.MINFILIA] = 'processEvent001_2',
    [bahamut.enpcClass.SERANELIEN] = 'processEvent001_3',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent001_4',
    [bahamut.enpcClass.NENEKANI] = 'processEvent000_5',
    [bahamut.enpcClass.GODFREY] = 'processEvent001_5',
    [bahamut.enpcClass.FENANA] = 'processEvent001_6',
    [bahamut.enpcClass.NONORU] = 'processEvent001_7',
    [bahamut.enpcClass.ALMXIO] = 'processEvent000_9',
    [bahamut.enpcClass.ZOXIO] = 'processEvent000_10',
    [bahamut.enpcClass.DILUXIO] = 'processEvent000_11',
}

-- 030_7 and 030_8 are dropped: Loam-Scented Lady 1001281 and Softhearted
-- Septuagenarian 1001279 stand in public 181 only.
local returnCrowdChatter =
{
    [bahamut.enpcClass.SERANELIEN] = 'processEvent030_2',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent030_3',
    [bahamut.enpcClass.GODFREY] = 'processEvent030_4',
    [bahamut.enpcClass.FENANA] = 'processEvent030_5',
    [bahamut.enpcClass.NONORU] = 'processEvent030_6',
}

-- Journal 15, 20 and 25 have no entry: 012_2 to 012_7 have no level-11 speaker
-- (1001015, 1001222, 1001379, 1001228, 1001229, 1001230) and the Gridania
-- reading of that cluster stays unknown.
local chatterByPhase =
{
    [0] = sandsCrowdEarlyChatter,
    [5] = companionWaitChatter,
    [10] = companionWaitChatter,
    [30] = returnCrowdChatter,
}

local sandsCrowd =
{
    bahamut.enpcClass.SERANELIEN,
    bahamut.enpcClass.SAHJA_ZHWAN,
    bahamut.enpcClass.NENEKANI,
    bahamut.enpcClass.GODFREY,
    bahamut.enpcClass.FENANA,
    bahamut.enpcClass.NONORU,
    bahamut.enpcClass.ALMXIO,
    bahamut.enpcClass.ZOXIO,
    bahamut.enpcClass.DILUXIO,
}

local returnCrowd =
{
    bahamut.enpcClass.SERANELIEN,
    bahamut.enpcClass.SAHJA_ZHWAN,
    bahamut.enpcClass.GODFREY,
    bahamut.enpcClass.FENANA,
    bahamut.enpcClass.NONORU,
}

-- Below level 22 the quest leaves the ward and the Sands alone: the archway
-- answers its ward menu, the crowd answers its own template, and the three
-- doors keep walking the player through as icon-less rows.
local isLevelMet = quest:levelGate()

-- Minfilia's accept prompt lives inside man20601, and the office scene is what
-- puts the player in the Solar, so her row waits on the level and the scene.
local function isOfficeSceneSeen(player, prog, activeQuest)
    return quest:meetsLevelRequirement(player) and
        quest:getFlag(activeQuest, 'OfficeSceneSeen')
end

local isInWakingSands = quest:inZone(bahamut.zone.MERCHANTS_WARD)
local isOutOfWakingSands = quest:outOfZone(bahamut.zone.MERCHANTS_WARD)

local isGroveSceneSeen = quest:flagCheck('GroveSceneSeen')
local isGroveSceneUnseen = quest:flagCheck(nil, 'GroveSceneSeen')

quest.phases =
{
    -- The market entrance is the only route into the level-11 copy that holds
    -- the Man206 roster, so a holder trades the ward menu for it at 0, 5, 10
    -- and 30 and gets it back at 15, 20 and 25.
    [0] =
    {
        enpcs = quest:appendEnpcs(
            {
                { enpc = bahamut.enpcClass.MINFILIA,         icon = bahamut.questIcon.MAP,  talk = isOfficeSceneSeen, when = isOfficeSceneSeen },
                -- talk stays true below level 22 so the topic reselect stays
                -- reachable; the Man206 row itself waits for the level.
                { enpc = bahamut.enpcClass.TATARU,           talk = true },
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.HIDE, talk = false,             push = true,             when = isLevelMet },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR, icon = bahamut.questIcon.NONE, talk = false,             push = true,             when = isLevelMet },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,  icon = bahamut.questIcon.NONE, talk = false,             push = true,             when = isLevelMet },
                { enpc = bahamut.enpcClass.MARKET_ENTRANCE,  icon = bahamut.questIcon.HIDE, talk = false,             push = isLevelMet,       when = isLevelMet },
            }, sandsCrowd, { talk = isLevelMet }),
    },

    [5] =
    {
        enpcs = quest:appendEnpcs(
            {
                bahamut.enpcClass.MINFILIA,
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.MARKET_ENTRANCE,  icon = bahamut.questIcon.HIDE, talk = false, push = true },
            }, sandsCrowd, {}),
    },

    [10] =
    {
        enpcs = quest:appendEnpcs(
            {
                bahamut.enpcClass.MINFILIA,
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR,        icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR,        icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,         icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.MARKET_ENTRANCE,         icon = bahamut.questIcon.HIDE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SNPC_RENDEZVOUS_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            }, sandsCrowd, {}),

        markers = { bahamut.journalMarker.togetherWeStand.GRIDANIA },
    },

    -- The Camp Nine Ivies trigger spawns on class 1090178, the conjurers'
    -- guild trigger class, so it reads through that pin rather than a
    -- duplicate constant for the same id.
    [15] =
    {
        enpcs =
        {
            bahamut.enpcClass.MINFILIA,
            bahamut.enpcClass.TATARU,
            { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
            { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
            { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,   icon = bahamut.questIcon.NONE, talk = false, push = true },
            { enpc = bahamut.enpcClass.CNJ_GUILD_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.togetherWeStand.NINE_IVIES },
    },

    -- Inside the content group the zone-in derive is skipped, so the waiter
    -- derives the 20 and 25 rows once the stations exist.
    [20] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.CNJ_GUILD_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false,           push = true },
            -- Retail floats the "!" over Dokixia once the grove scene has played
            -- (d6EBh9gFSVY 00:09:13).
            { enpc = bahamut.enpcClass.DOKIXIA,           icon = bahamut.questIcon.HIDE, when = isGroveSceneSeen },
        },

        markers =
        {
            { marker = bahamut.journalMarker.togetherWeStand.MOONSPORE_APPROACH, when = isGroveSceneUnseen },
            { marker = bahamut.journalMarker.togetherWeStand.DOKIXIA,            when = isGroveSceneSeen },
        },
    },

    [25] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.CNJ_GUILD_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            -- Retail floats the "!" over Flaxio on the carry (d6EBh9gFSVY 00:13:48).
            { enpc = bahamut.enpcClass.FLAXIO,            icon = bahamut.questIcon.HIDE },
        },

        markers = { bahamut.journalMarker.togetherWeStand.FLAXIO },
    },

    [30] =
    {
        enpcs = quest:appendEnpcs(
            {
                { enpc = bahamut.enpcClass.TATARU,           icon = bahamut.questIcon.PLATE },
                bahamut.enpcClass.MINFILIA,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.MARKET_ENTRANCE,  icon = bahamut.questIcon.HIDE, talk = false, push = true },
            }, returnCrowd, {}),

        markers =
        {
            -- The client ships no Man206 Tataru marker and this quest's 11001407
            -- is the market entrance, so the in-Sands pin is Fade to White's.
            { marker = bahamut.journalMarker.fadeToWhite.TATARU,              when = isInWakingSands },
            { marker = bahamut.journalMarker.togetherWeStand.MARKET_ENTRANCE, when = isOutOfWakingSands },
        },
    },
}

quest.onStart = function(player, activeQuest)
    player:endEvent()
    local result = quest:transition(player,
        {
            milestone = 'quest:start',
            prog = { from = quest:getProg(player), to = 0 },
            journal = { phase = 0 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    -- The pearl belongs to Prog 0 and arms once per grant; Tataru's nag is the
    -- only read it carries and it never advances.
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
end

-- Tataru's topic list carries the reselect topic below level 22, where the
-- Prog 0 Man206 row would answer nothing, so it stays off the list until then.
quest.isTalkTopicOffered = function(player, activeQuest, npc)
    return npc:getActorClassId() ~= bahamut.enpcClass.TATARU or
        quest:getProg(player) ~= 0 or isLevelMet(player)
end

-- The west office door is the Solar's own entrance: the first push plays the
-- audience scene and arms Minfilia, later pushes only walk the player in.
local function officeWestDoorOnPush(player, activeQuest, sequence)
    -- The door class asks the client's own move question before it moves anyone,
    -- and this route answers ahead of the door template, so the ask is replayed
    -- here. A declined ask closes the window where the player stands.
    if not quest:askDoorMove(player) then
        return
    end

    if sequence == 0 and not quest:getFlag(activeQuest, 'OfficeSceneSeen') then
        quest:delegate(player, activeQuest, 'processEventUdowntownrectStart')
        quest:setFlag(activeQuest, 'OfficeSceneSeen', true)
        -- The warp below stays inside zone 181, so no zone-in derive follows
        -- to pick up Minfilia's freshly gated row.
        bahamut.quest.refreshENpcs(activeQuest)
    end

    player:endEvent()
    getWorldManager():warpToPosition(player, -126.200, 1.200, -160.000, 1.600)
end

-- The camp ask and the launch. A retry pushed at journal 20 or 25 skips the
-- sylphs' plea and only re-runs the ask.
local function startGroveDuty(player, activeQuest, playScene)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 then
        player:endEvent()
        return
    end

    if playScene and not quest:getFlag(activeQuest, 'NineIviesSceneSeen') then
        -- The companion identity rides every scene this quest plays. bahamut's own
        -- getter names fix the slot order that the packet builder and every shipped
        -- spec read; the client's labels for the same five slots run in another order.
        if quest:delegateCompanion(player, activeQuest, 'pE13') ~= 1 then
            player:endEvent()
            return
        end

        quest:setFlag(activeQuest, 'NineIviesSceneSeen', true)
    end

    player:endEvent()

    if activeQuest:getPhase() ~= 20 then
        -- A retry re-enters at journal 15 with the milestone already spent, so
        -- the journal-only write is what restores the grove row.
        if quest:advanceTo(player, 20, 'nineivies:duty') ~= 'applied' then
            activeQuest:nextPhase(20)
        end
    end

    quest:enterContent(player, 'grove', { x = 1882.422, y = 34.153, z = -1018.115, rot = 1.392 })
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local phase = activeQuest:getPhase()
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.MARKET_ENTRANCE then
        player:endEvent()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 11, 15, -205.250, 0.000, -160.000, 1.550, bahamut.zone.MERCHANTS_WARD)
        return
    elseif classId == bahamut.enpcClass.SANDS_EXIT_DOOR then
        if not quest:askDoorMove(player) then
            return
        end

        player:endEvent()
        bahamut.teleport.to(player, bahamut.teleport.id.ULDAH_MERCHANTS_WARD_EXIT, bahamut.spawn.NO_ANIM)
        return
    elseif classId == bahamut.enpcClass.OFFICE_WEST_DOOR then
        officeWestDoorOnPush(player, activeQuest, sequence)
        return
    elseif classId == bahamut.enpcClass.OFFICE_EAST_DOOR then
        if not quest:askDoorMove(player) then
            return
        end

        player:endEvent()
        getWorldManager():warpToPosition(player, -142.750, 1.000, -160.000, -1.600)
        return
    elseif sequence == 10 and classId == bahamut.enpcClass.SNPC_RENDEZVOUS_TRIGGER then
        -- pE12 arms the client's default fade, so the rendezvous takes no warp.
        quest:delegateCompanion(player, activeQuest, 'pE12')
        player:endEvent()
        quest:advanceTo(player, 15, 'gridania:rendezvous')
        return
    elseif classId == bahamut.enpcClass.CNJ_GUILD_TRIGGER and
        player:getZoneId() == bahamut.zone.EAST_SHROUD and
        (phase == 15 or phase == 20 or phase == 25) then
        -- Class 1090178 also spawns in the Gridania guild interior, so only the
        -- camp's own trigger opens the duty.
        startGroveDuty(player, activeQuest, phase == 15)
        return
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if sequence == 0 and classId == bahamut.enpcClass.MINFILIA then
        -- The decline text plays inside the scene, so any result but 1 leaves
        -- her armed and says nothing.
        if quest:delegate(player, activeQuest, 'processEvent001') == 1 then
            player:endEvent()
            quest:advanceTo(player, 5, 'solar:accept')
            activeQuest:newNpcLsMsg(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
            getWorldManager():warpToPosition(player, -142.750, 1.000, -160.000, -1.600)
            return
        end
    elseif sequence == 5 and classId == bahamut.enpcClass.TATARU then
        -- Say parameter 1 is the companion's nickname; parameter 2 is unidentified and
        -- the personality is the standing guess.
        quest:delegateCompanionTopic(player, activeQuest, 'processEvent001_2')
    elseif sequence == 10 and classId == bahamut.enpcClass.TATARU then
        quest:delegateCompanionTopic(player, activeQuest, 'processEvent010_2')
    elseif (sequence == 5 or sequence == 10) and classId == bahamut.enpcClass.MINFILIA then
        -- The retail record cannot tell the two speakers apart, so Minfilia
        -- answers Tataru's topic; the binding is a calibration.
        quest:delegateCompanionTopic(player, activeQuest, 'processEvent001_2')
    else
        quest:delegateChatter(player, activeQuest, classId, chatterByPhase[sequence])
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- The companion's farewell, indexed by player:getSNpcPersonality() (1-9). Ids
-- 338, 345, 349 and 353 are raw because their data/quest_texts.yaml macro rows
-- are unknown and the generator pins no constant for them.
local companionFarewellPacks =
{
    [1] = { textId.SYLPHS_SAY_SO_WOULD_HELPING, textId.THOUGH_WOULD_RARE_OPPORTUNITY_TAKE, textId.MOONSPORE_GROVE_CANNOT_SAY_HAVE, textId.ASSUME_BOTH_HAVE_PREPARATIONS_MAKE },
    [2] = { textId.HELP_SYLPHS_THOSE_FUNNY_LITTLE, textId.SAID_IVE_NEVER_BEEN_ONE, 349, textId.IF_CASE_WILL_HAVE_PREPARE },
    [3] = { textId.SYLPHS_THEY_FIVE_RACES_REALLY, textId.YET_MUST_ADMIT_OPPORTUNITY_WORK, textId.BELIEVE_SHALL_ACCOMPANY_MOONSPORE_GROVE, textId.LISTEN_CAREFULLY_COMPANION_WILL_TRAVEL },
    [4] = { textId.SYLPHS_BUT_THINK_WISE, textId.NO_RIGHT_WILL_ALLOW_MYSELF, textId.WILL_ACCOMPANY_SHALL_AID_SYLPHS, textId.LOCATION_MOONSPORE_GROVE_ONLY_KNOW },
    [5] = { textId.S_S_S_SYLPHS_BUT, textId.OH_BUT_THATS_JUST_WHAT, textId.B_BUT_WHICH_TREE_DONT, textId.NO_NO_NEED_MAKE_JOURNEY },
    [6] = { textId.SAVING_SYLVAN_SPRITES_INVASION_IMPERIAL, textId.THEN_AGAIN_ACTIVELY_ENGAGING_OUR, 353, textId.AM_SURE_SAFE_ASSUME_WELL },
    [7] = { textId.AH_SYLPHS_SUCH_PRETTY_WORD, 345, textId.HMMM_RATHER_THINK_IM_WARMING, textId.WELL_THEN_LET_RENDEZVOUS_THERE },
    [8] = { textId.SYLPHS_THEY_ONE_O_THEM, textId.ANYROAD_ILL_GLADLY_BIT_TH, textId.NOW_WHERE_YE_RECKON_MOONSPORE, textId.IF_MIGHT_BEST_OFF_BEGINNIN },
    [9] = { 338, textId.THEN_AGAIN_AINT_ONE_SHY, textId.JUST_SO_HAPPENS_KNOW_ALL, textId.RUN_ALONG_FIND_YOURSELF_CARRIAGE },
}

-- Hand written rather than declared: the read quest.npcLsFlow synthesizes is
-- gated on linkshell 1, and the Path of the Twelve is its own linkshell row.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    local advanced = false
    if from == bahamut.npcLinkshell.PATH_OF_THE_TWELVE then
        local sequence = quest:getProg(player)

        if sequence == 0 then
            player:sendGameMessageLocalizedDisplayName(
                activeQuest,
                textId.GREETINGS_WALKER_WORD_HAS_HAVE,
                bahamut.messageType.NPC_LINKSHELL,
                bahamut.displayName.TATARU)
            activeQuest:endOfNpcLsMsgs()
        elseif sequence == 5 then
            -- No capture reads a third-pack line; that pack is sheet-only.
            local pack = companionFarewellPacks[player:getSNpcPersonality()] or
                companionFarewellPacks[1]
            player:sendGameMessageCustomSender(
                activeQuest,
                pack[msgStep],
                bahamut.messageType.NPC_LINKSHELL,
                player:getSNpcNickname())

            if msgStep >= #pack then
                activeQuest:endOfNpcLsMsgs()
                advanced = quest:advanceTo(player, 10, 'linkshell:010') == 'applied'
            else
                activeQuest:readNpcLsMsg()
            end
        end
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

-- The companion's nickname lands on journal parameter 6, which rows 201 to 203
-- read as the travelling companion's name.
quest.getJournalInformation = function(player, activeQuest)
    return 0, 0, 0, 0, 0, player:getSNpcNickname()
end

local podlingReward = { keyItems = { bahamut.item.PODLING } }

-- Every park can outlive its handle, so each waiter step resolves the quest
-- again and stops unless the grove escort is still the live phase.
local function refreshDutyQuest(player)
    return quest:getActiveAt(player, 20)
end

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.TOGETHER_WE_STAND)
    if activeQuest == nil then
        return
    end

    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    activeQuest = refreshDutyQuest(player)
    if activeQuest == nil then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    while true do
        -- waitForSignalOr parks on a pair, so the pair is re-derived from the
        -- carry flag after every yield: an uncarried podling leaves the grove
        -- scene and the pickup live, a carried one only the delivery.
        local fired
        if quest:getFlag(activeQuest, 'CarryingPodling') then
            fired = waitForSignalOr('man206PodlingDelivered', 'man206GroveScene')
        else
            fired = waitForSignalOr('man206GroveScene', 'man206PodlingPickup')
        end

        activeQuest = refreshDutyQuest(player)
        if activeQuest == nil then
            return
        end

        if fired == 'man206GroveScene' then
            kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
            activeQuest = refreshDutyQuest(player)
            if activeQuest == nil then
                return
            end

            -- The only HQ cutscene in the tree and director-owned, so nothing
            -- past this point reads its result: the escort continues even if
            -- the client refuses to play it.
            quest:delegate(player, activeQuest, 'processEvent016')
            activeQuest = refreshDutyQuest(player)
            if activeQuest == nil then
                return
            end

            quest:setFlag(activeQuest, 'GroveSceneSeen', true)
            activeQuest:updateENpcs()
            player:endEvent()
        elseif fired == 'man206PodlingPickup' and
            bahamut.questReward.check(player, podlingReward) ~= bahamut.invError.SUCCESS then
            -- A full key item package leaves the pickup live for the next signal.
        elseif fired == 'man206PodlingPickup' then
            kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
            activeQuest = refreshDutyQuest(player)
            if activeQuest == nil then
                return
            end

            quest:delegateCompanion(player, activeQuest, 'pE20')
            activeQuest = refreshDutyQuest(player)
            if activeQuest == nil then
                return
            end

            bahamut.questReward.grant(player, podlingReward)
            player:addStatusEffect(bahamut.statusEffect.INTACT_PODLING_TOTING, 1, 0, 3600, 0)
            quest:setFlag(activeQuest, 'CarryingPodling', true)
            -- A journal-only 25: the Prog holds at 20 until the delivery.
            activeQuest:nextPhase(25)
            activeQuest:updateENpcs()
            player:endEvent()
        else
            kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
            activeQuest = refreshDutyQuest(player)
            if activeQuest == nil then
                return
            end

            player:removeStatusEffect(bahamut.statusEffect.INTACT_PODLING_TOTING)
            local keyItems = player:getItemPackage(bahamut.inventoryLocation.KEYITEMS)
            if keyItems:hasItem(bahamut.item.PODLING) then
                keyItems:removeItem(bahamut.item.PODLING, 1)
            end

            quest:setFlag(activeQuest, 'CarryingPodling', false)

            quest:delegateCompanion(player, activeQuest, 'pE30')
            activeQuest = refreshDutyQuest(player)
            if activeQuest == nil then
                return
            end

            local result = quest:transition(player,
                {
                    milestone = 'podling:delivered',
                    prog = { from = 20, to = 30 },
                    journal = { phase = 30 },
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
            getWorldManager():changeZone(player, nil, 0, 15, 1700.337, 20.022, -866.217, 1.483, bahamut.zone.EAST_SHROUD)
            return
        end
    end
end

-- Inside the duty the companion answers its own stealth warning in place and
-- never moves the journal. Personality 8 reads 567, which carries no constant,
-- so the pack is arithmetic off its pinned base.
local function pathCompanionOnTrigger(player, npc, activeQuest)
    player:sendGameMessage(npc,
        textId.BELIEVE_SAW_SEVERAL_IMPERIAL_SOLDIERS + player:getSNpcPersonality() - 1,
        bahamut.messageType.SYSTEM)
    player:endEvent()
end

-- The casters' client talk turns, texts 539 to 541, bound by class.
-- Retail shows Almxio's in a talk window (d6EBh9gFSVY 00:05:22). Zoxio's line repeats on each pass, a lead that his is a talk too.
local sylphStationTalk =
{
    [bahamut.enpcClass.ZOXIO] = 'processEvent016_1',
    [bahamut.enpcClass.ALMXIO] = 'processEvent016_2',
    [bahamut.enpcClass.DILUXIO] = 'processEvent016_3',
}

-- Concealment is the duty's run state, so a talk only bumps this counter and
-- the content tick answers each change.
local function requestConcealment(player)
    quest:setCharVar(player, 'ConcealRequest', (quest:getCharVar(player, 'ConcealRequest') or 0) + 1)
end

local function sylphStationOnTrigger(player, npc, activeQuest)
    local eventName = sylphStationTalk[npc:getActorClassId()]
    if eventName ~= nil then
        requestConcealment(player)
        quest:delegate(player, activeQuest, eventName)
    end

    player:endEvent()
end

-- A carried podling gets Dokixia's urging, text 571, and a fresh cloak. After the grove scene the content tick
-- raises the pickup on approach; her talk raises the same signal for a player who stops short of the circle,
-- and the engine holds that signal until the talk ends.
local function dokixiaOnTrigger(player, npc, activeQuest)
    if quest:getFlag(activeQuest, 'CarryingPodling') then
        requestConcealment(player)
        quest:delegate(player, activeQuest, 'processEvent020_2')
    elseif quest:getFlag(activeQuest, 'GroveSceneSeen') then
        sendSignal('man206PodlingPickup')
    end

    player:endEvent()
end

-- The content tick raises the delivery on approach; the talk raises the same signal for a player who stops
-- short of the circle. The client ships no Flaxio talk turn in the duty, so an empty-handed talk closes silently.
local function flaxioOnTrigger(player, npc, activeQuest)
    if quest:getFlag(activeQuest, 'CarryingPodling') then
        sendSignal(bahamut.instance.outcomes.SimpleContentMan20601.winSignal)
    end

    player:endEvent()
end

-- sqrwa goes before the completion, which clears the quest handle a queued delegate carries. Neither caller
-- runs under a recorded completion, so the transition names its own cause.
local function payReward(player, activeQuest)
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = quest:getProg(player), to = 30 },
            journal = { phase = 30 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        -- The client ships Man300's accept inside pEStart and its holder pearl
        -- rides this grant, so the payout hands the story on.
        quest:completeAndStartSequel(player, bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN)
    end
end

-- man20640 fades back in only after a warp, so the turn-in rides the
-- after-warp director out to the Merchant Wards and quest.onNotice pays the
-- reward as it lands.
local function tataruTurnInOnFinish(player, npc, activeQuest)
    quest:setFlag(activeQuest, 'RewardSceneSeen', true)
    player:endEvent()
    -- The warp crosses out of the level-11 copy, so the notice director has to
    -- be minted in the zone it lands in or the zone-in drops it.
    quest:kickNoticeDirector(player, { zoneId = bahamut.zone.ULDAH })
    bahamut.teleport.to(player, bahamut.teleport.id.ULDAH_MERCHANTS_WARD_EXIT, bahamut.spawn.NO_ANIM)
end

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onNotice = function(player, activeQuest, target)
    if quest:getProg(player) == 30 and quest:getFlag(activeQuest, 'RewardSceneSeen') then
        dismissNowLoadingVeil(player, activeQuest)
        -- The veil lift parks, and a park can outlive its handle.
        activeQuest = player:getQuest(bahamut.quest.mainScenario.TOGETHER_WE_STAND)
        if activeQuest ~= nil then
            payReward(player, activeQuest)
        end
    end

    player:endEvent()
end

local function tataruFallbackOnTrigger(player, npc, activeQuest)
    payReward(player, activeQuest)
    player:endEvent()
end

quest.sections =
{
    -- The escort's companion and the five sylphs, spawned by the content
    -- script under their bare unique ids, so each key folds to itself.
    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.EAST_SHROUD] =
        {
            ['Path_Companion'] = { onTrigger = pathCompanionOnTrigger },
            ['Zoxio'] = { onTrigger = sylphStationOnTrigger },
            ['Almxio'] = { onTrigger = sylphStationOnTrigger },
            ['Diluxio'] = { onTrigger = sylphStationOnTrigger },
            ['Dokixia'] = { onTrigger = dokixiaOnTrigger },
            ['Flaxio'] = { onTrigger = flaxioOnTrigger },
        },
    },

    -- Tataru pays the tale out inside the level-11 copy of the Waking Sands,
    -- so the route keys her spawn there and not the public 181 one.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 30 and not quest:getFlag(activeQuest, 'RewardSceneSeen')
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Man206_Ws_Tataru'] = quest:progressEvent('processEvent040'),

            onFinish =
            {
                ['processEvent040'] = tataruTurnInOnFinish,
            },
        },
    },

    -- A notice lost on the way out leaves the scene seen and the reward unpaid.
    -- Tataru pays it on the next talk, the two checks never both holding.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 30 and quest:getFlag(activeQuest, 'RewardSceneSeen')
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Man206_Ws_Tataru'] = { onTrigger = tataruFallbackOnTrigger },
        },
    },
}

return quest
