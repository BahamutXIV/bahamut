-----------------------------------
-- Quest: Forever Taken
-- Quest ID: 110016
-- Quest Actor: Man304
-- Wiki: https://bahamut.miraheze.org/wiki/Forever_Taken
-- Seq 0: Zoxio's pearl and Hedyn's offer in the Peasants Ward; the journal sits at phase 1
-- Seq 1: the five Silvertear soil points in Mor Dhona; journal phase 0
-- Seq 5: the unaspected crystals delivered to Hedyn
-- Seq 10: the Ashcrown pearl and the return to the Waking Sands
-- Seq 20: the assembly in the Sands main hall
-- Seq 25: the landing in Ul'dah and Minfilia's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.FOREVER_TAKEN, 'Quest/QuestDirectorEventMan30401')

quest.flags =
{
    Buried1 = 0,
    Buried2 = 1,
    Buried3 = 2,
    Buried4 = 3,
    Buried5 = 4,
    Collected1 = 5,
    Collected2 = 6,
    Collected3 = 7,
    Collected4 = 8,
    Collected5 = 9,
    RewardSceneSeen = 10,
}

quest.counters =
{
    -- Quest parameter 2: the journal's "Unaspected Crystal x N" line below phase 10.
    crystals = 0,
    -- The element Memezofu, Cliaux and the soil ask for; 1..6 is fire, ice, wind, earth, lightning, water.
    element = 1,
}

quest.rewards =
{
    -- 26500 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/
    -- derived/quest-exp-rewards.csv:17 and 102000 gil per the client's
    -- quest_new_reward.csv row 110016; retail prints both (GF6LZnzhPRM 00:12:40, 00:12:42.7).
    ['completion:event'] = { exp = 26500, gil = 102000 },
}

-- Toll of the Warden's payout grants this quest, so no offer consults this.
quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.TOLL_OF_THE_WARDEN)
end

-- The engine prints "objectives complete!" (25225) whenever this answers true after a
-- quest write, and retail never shows it in this quest (GF6LZnzhPRM 00:06:30, 00:12:40).
quest.canCompleteQuest = function(player)
    return false
end

-- The Sands main hall after the assembly: the companion alone, no combat.
quest.contentAreas =
{
    assembly =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man30401',
        content = 'SimpleContentMan30401',
        contentZoneId = bahamut.zone.MERCHANTS_WARD,
        from = 'currentArea',
    },
}

local textId = bahamut.questText.foreverTaken

-- The Sands exit door's street landing (ObjectEventDoor.lua ULDAH_STREET); retail lands
-- the finale on a public Ul'dah street (GF6LZnzhPRM 00:12:40).
local uldahStreet = { x = -216.52, y = 190, z = 30.5, rot = 2.32 }

-- Element e is text case e of rows 482, 488 and 494 and item 1000008 + e.
local elementCrystals =
{
    bahamut.item.FIRE_CRYSTAL,
    bahamut.item.ICE_CRYSTAL,
    bahamut.item.WIND_CRYSTAL,
    bahamut.item.EARTH_CRYSTAL,
    bahamut.item.LIGHTNING_CRYSTAL,
    bahamut.item.WATER_CRYSTAL,
}

-- The two talks the client's man304 script gives the element as their text argument.
local elementTalks = { processEvent001_3 = true, processEvent001_6 = true }

-- Mirke's pre-offer lines; retail also plays them after the accept (3U0k13DObZg 00:03:34, 00:03:54).
local wardOfferChatter =
{
    [bahamut.enpcClass.DILUXIO] = 'processEvent000_2',
    [bahamut.enpcClass.LANXIO] = 'processEvent000_3',
    [bahamut.enpcClass.NYXIA] = 'processEvent000_4',
    [bahamut.enpcClass.GONAXIA] = 'processEvent000_5',
    [bahamut.enpcClass.ZEXIA] = 'processEvent000_6',
    [bahamut.enpcClass.PANNIXIA] = 'processEvent000_7',
    [bahamut.enpcClass.DAXIA] = 'processEvent000_8',
    [bahamut.enpcClass.MEMEZOFU] = 'processEvent000_9',
    [bahamut.enpcClass.YOYOKA] = 'processEvent000_10',
    [bahamut.enpcClass.CENMIN] = 'processEvent000_11',
    [bahamut.enpcClass.CLIAUX] = 'processEvent000_12',
    [bahamut.enpcClass.MAUCOLYN] = 'processEvent000_13',
}

-- Memezofu and Cliaux name the element the soil will ask for.
local wardAcceptedChatter =
{
    [bahamut.enpcClass.HEDYN] = 'processEvent001_2',
    [bahamut.enpcClass.MEMEZOFU] = 'processEvent001_3',
    [bahamut.enpcClass.YOYOKA] = 'processEvent001_4',
    [bahamut.enpcClass.CENMIN] = 'processEvent001_5',
    [bahamut.enpcClass.CLIAUX] = 'processEvent001_6',
    [bahamut.enpcClass.MAUCOLYN] = 'processEvent000_13',
    [bahamut.enpcClass.DILUXIO] = 'processEvent000_2',
    [bahamut.enpcClass.LANXIO] = 'processEvent000_3',
    [bahamut.enpcClass.NYXIA] = 'processEvent000_4',
    [bahamut.enpcClass.GONAXIA] = 'processEvent000_5',
    [bahamut.enpcClass.ZEXIA] = 'processEvent000_6',
    [bahamut.enpcClass.PANNIXIA] = 'processEvent000_7',
    [bahamut.enpcClass.DAXIA] = 'processEvent000_8',
}

-- The ward after the glow (ieGHXmlEfEc 00:02:15-00:02:50) and the Sands atrium; Cliaux's 005_1 is Mirke's tag.
local deliveredChatter =
{
    [bahamut.enpcClass.HEDYN] = 'processEvent001_2',
    [bahamut.enpcClass.MEMEZOFU] = 'processEvent001_3',
    [bahamut.enpcClass.CENMIN] = 'processEvent005_2',
    [bahamut.enpcClass.CLIAUX] = 'processEvent005_1',
    [bahamut.enpcClass.TATARU] = 'processEvent010_2',
    [bahamut.enpcClass.SERANELIEN] = 'processEvent010_3',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent010_4',
    [bahamut.enpcClass.NENEKANI] = 'processEvent010_5',
    [bahamut.enpcClass.GODFREY] = 'processEvent010_6',
    [bahamut.enpcClass.FENANA] = 'processEvent010_7',
    [bahamut.enpcClass.NONORU] = 'processEvent010_8',
}

-- Keyed by journal phase: Prog 0 is journal 1 and Prog 1 journal 0.
local chatterByPhase =
{
    [1] = wardOfferChatter,
    [0] = wardAcceptedChatter,
    [10] = deliveredChatter,
}

local wardCrowd =
{
    bahamut.enpcClass.DILUXIO,
    bahamut.enpcClass.LANXIO,
    bahamut.enpcClass.NYXIA,
    bahamut.enpcClass.GONAXIA,
    bahamut.enpcClass.ZEXIA,
    bahamut.enpcClass.PANNIXIA,
    bahamut.enpcClass.DAXIA,
    bahamut.enpcClass.MEMEZOFU,
    bahamut.enpcClass.YOYOKA,
    bahamut.enpcClass.CENMIN,
    bahamut.enpcClass.CLIAUX,
    bahamut.enpcClass.MAUCOLYN,
}

local deliveredCrowd =
{
    bahamut.enpcClass.HEDYN,
    bahamut.enpcClass.MEMEZOFU,
    bahamut.enpcClass.CENMIN,
    bahamut.enpcClass.CLIAUX,
    bahamut.enpcClass.TATARU,
    bahamut.enpcClass.SERANELIEN,
    bahamut.enpcClass.SAHJA_ZHWAN,
    bahamut.enpcClass.NENEKANI,
    bahamut.enpcClass.GODFREY,
    bahamut.enpcClass.FENANA,
    bahamut.enpcClass.NONORU,
}

-- The ward copy's exit and office doors spawn under the Sands door classes.
local wardDoors =
{
    bahamut.enpcClass.SANDS_EXIT_DOOR,
    bahamut.enpcClass.OFFICE_WEST_DOOR,
    bahamut.enpcClass.OFFICE_EAST_DOOR,
}

local soilPoints =
{
    { enpc = bahamut.enpcClass.SILVERTEAR_SOIL_1, marker = bahamut.journalMarker.foreverTaken.SILVERTEAR_SOIL_1 },
    { enpc = bahamut.enpcClass.SILVERTEAR_SOIL_2, marker = bahamut.journalMarker.foreverTaken.SILVERTEAR_SOIL_2 },
    { enpc = bahamut.enpcClass.SILVERTEAR_SOIL_3, marker = bahamut.journalMarker.foreverTaken.SILVERTEAR_SOIL_3 },
    { enpc = bahamut.enpcClass.SILVERTEAR_SOIL_4, marker = bahamut.journalMarker.foreverTaken.SILVERTEAR_SOIL_4 },
    { enpc = bahamut.enpcClass.SILVERTEAR_SOIL_5, marker = bahamut.journalMarker.foreverTaken.SILVERTEAR_SOIL_5 },
}

-- Below level 34 on the active class Man304 claims no talk and marks nothing.
local isLevelMet = quest:levelGate()

local function isHedynMarked(player)
    return player:getZoneId() == bahamut.zone.PEASANTS_WARD
end

local function isGridaniaEntranceMarked(player)
    return player:getZoneId() ~= bahamut.zone.PEASANTS_WARD
end

-- The offer's markers also wait for the level.
local function isHedynOfferMarked(player)
    return isLevelMet(player) and isHedynMarked(player)
end

local function isGridaniaEntranceOfferMarked(player)
    return isLevelMet(player) and isGridaniaEntranceMarked(player)
end

local function isSandsMainHallMarked(player)
    return player:getZoneId() == bahamut.zone.MERCHANTS_WARD
end

local function isUldahEntranceMarked(player)
    return player:getZoneId() ~= bahamut.zone.MERCHANTS_WARD
end

-- The archway class also spawns in the zone-180 market copies; only the city archway routes here.
local isInUldah = quest:inZone(bahamut.zone.ULDAH)

-- The level-12 Sands copy holds Minfilia's fallback row (Man300_Ws_Minfilia).
local function isInSandsAtrium(player)
    if player:getZoneId() ~= bahamut.zone.MERCHANTS_WARD then
        return false
    end

    local area = player:getPrivateArea()
    return area ~= nil and area.name == 'PrivateAreaMasterPast' and area.type == 12
end

-- A holder without Teleport leaves by the exit, and the office doors reach the reception room.
local function appendWardDoors(enpcs)
    for _, enpc in ipairs(wardDoors) do
        enpcs[#enpcs + 1] = { enpc = enpc, icon = bahamut.questIcon.NONE, talk = false, push = true }
    end

    return enpcs
end

-- A point answers, with the "!", until it is collected; its marker goes at the bury (imM0bp7VAmA 00:01:23, 00:02:20).
local function appendSoilPoints(enpcs)
    for point, soil in ipairs(soilPoints) do
        local function isUncollected(player, prog, activeQuest)
            return not quest:getFlag(activeQuest, 'Collected' .. point)
        end
        enpcs[#enpcs + 1] = { enpc = soil.enpc, icon = bahamut.questIcon.MAP, talk = isUncollected, when = isUncollected }
    end

    return enpcs
end

local function newSoilMarkers()
    local markers = {}
    for point, soil in ipairs(soilPoints) do
        markers[#markers + 1] =
        {
            marker = soil.marker,
            when = function(player, prog, activeQuest)
                return not quest:getFlag(activeQuest, 'Buried' .. point) and
                    not quest:getFlag(activeQuest, 'Collected' .. point)
            end,
        }
    end

    return markers
end

quest.phases =
{
    -- Prog 0, the holder: journal 1 renders no current objective.
    [1] =
    {
        -- The engine-hook route answers only the classes a phase declares.
        enpcs = appendWardDoors(quest:appendEnpcs(
            {
                -- Talk rows take MAP: a live walk saw HIDE (wire 3) hide Hedyn on receipt.
                { enpc = bahamut.enpcClass.HEDYN, icon = bahamut.questIcon.MAP, talk = isLevelMet, when = isLevelMet },
            }, wardCrowd, { talk = isLevelMet })),

        markers =
        {
            { marker = bahamut.journalMarker.foreverTaken.GRIDANIA_MARKET_ENTRANCE, when = isGridaniaEntranceOfferMarked },
            { marker = bahamut.journalMarker.foreverTaken.HEDYN,                    when = isHedynOfferMarked },
        },
    },

    -- Prog 1: accepted, bound for Mor Dhona.
    [0] =
    {
        enpcs = appendSoilPoints(appendWardDoors(quest:appendEnpcs({ bahamut.enpcClass.HEDYN }, wardCrowd, {}))),
        markers = newSoilMarkers(),
    },

    [5] =
    {
        enpcs = appendWardDoors(
            {
                { enpc = bahamut.enpcClass.HEDYN, icon = bahamut.questIcon.MAP },
            }),

        markers =
        {
            { marker = bahamut.journalMarker.foreverTaken.HEDYN,                    when = isHedynMarked },
            { marker = bahamut.journalMarker.foreverTaken.GRIDANIA_MARKET_ENTRANCE, when = isGridaniaEntranceMarked },
        },
    },

    [10] =
    {
        enpcs = appendWardDoors(quest:appendEnpcs(
            {
                { enpc = bahamut.enpcClass.MARKET_ENTRANCE,    icon = bahamut.questIcon.HIDE, talk = false, push = isInUldah, when = isInUldah },
                { enpc = bahamut.enpcClass.SANDS_HALL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            }, deliveredCrowd, {})),

        markers =
        {
            { marker = bahamut.journalMarker.foreverTaken.ULDAH_MARKET_ENTRANCE, when = isUldahEntranceMarked },
            { marker = bahamut.journalMarker.foreverTaken.SANDS_MAIN_HALL,       when = isSandsMainHallMarked },
        },
    },

    -- A relog drops the content area; the archway and the hall relaunch the duty.
    [20] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.MARKET_ENTRANCE,    icon = bahamut.questIcon.NONE, talk = false, push = isInUldah },
            { enpc = bahamut.enpcClass.SANDS_HALL_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },
    },

    -- A lost notice leaves the reward to Minfilia in the level-12 copy.
    [25] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.MARKET_ENTRANCE, icon = bahamut.questIcon.NONE,  talk = false,          push = isInUldah },
            { enpc = bahamut.enpcClass.MINFILIA,        icon = bahamut.questIcon.PLATE, when = isInSandsAtrium },
        },
    },
}

local function getElement(activeQuest)
    return activeQuest:getCounter(quest.counters.element)
end

local function delegateChatter(player, activeQuest, phase, classId)
    local chatter = chatterByPhase[phase]
    local eventName = chatter and chatter[classId]
    if eventName == nil then
        return
    end

    if elementTalks[eventName] then
        quest:delegate(player, activeQuest, eventName, getElement(activeQuest))
    else
        quest:delegate(player, activeQuest, eventName)
    end
end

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
            -- Row 110016 tests phases 0, 5, 10-19, 20 and 25, so 1 renders no current objective.
            journal = { phase = 1 },
            -- onStart runs on the resume of Toll of the Warden's after-warp notice.
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    -- Zoxio's call (man304 row 1) arms once per grant and never advances.
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.ASHCROWN_CONSORTIUM)
end

-- Hand written rather than declared: the read quest.npcLsFlow synthesizes is
-- gated on linkshell 1, and the Ashcrown Consortium is its own linkshell row.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    if from == bahamut.npcLinkshell.ASHCROWN_CONSORTIUM then
        -- A read only reaches here with a message pending, so every read ends the glow:
        -- Zoxio's call until the turn-in re-arms the linkshell with Hedyn's summons.
        -- The client fills $EB(1) with the forename itself (its man304 script says row 459
        -- with no argument), so rows 1 and 506 carry no name argument.
        if quest:getProg(player) < 10 then
            player:sendGameMessageLocalizedDisplayName(activeQuest, textId.HELP_NEEDED_HELP_NEEDED_RIGHT,
                bahamut.messageType.NPC_LINKSHELL, bahamut.displayName.ZOXIO)
        else
            -- The 2012 sheet's summons after the turn-in (GF6LZnzhPRM 00:08:21).
            player:sendGameMessageLocalizedDisplayName(activeQuest, textId.HAVE_RECEIVED_WORD_LADY_TATARU,
                bahamut.messageType.NPC_LINKSHELL, bahamut.displayName.HEDYN)
        end

        activeQuest:endOfNpcLsMsgs()
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Journal parameter 1 is quest parameter 2, the crystals collected, which the item line
-- reads while the phase is below 10. Parameter 6 is the nickname rows 214, 216 and 217 read.
quest.getJournalInformation = function(player, activeQuest)
    return activeQuest:getCounter(quest.counters.crystals), 0, 0, 0, 0, player:getSNpcNickname()
end

-- man30420 fades in after a warp, and the content launch is that warp. A relog at
-- Prog 20 drops the content area, so the hall relaunches without the scene.
local function startAssembly(player, activeQuest, sequence)
    if sequence == 10 then
        -- pES, pE10, pE20 and pE30 read the companion tuple as A3..A7 in the client's man304 script.
        quest:delegateCompanion(player, activeQuest, 'pE20')
        player:endEvent()
        if quest:advanceTo(player, 20, 'sands:assembly') ~= 'applied' then
            return
        end
    else
        player:endEvent()
    end

    -- Beside the companion's end mark on the landing inside door 1, facing him (a calibration).
    quest:enterContent(player, 'assembly', { x = -191.581, y = -2.0, z = -184.934, rot = 1.571 })
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.MARKET_ENTRANCE then
        player:endEvent()
        -- The level-12 Sands copy holds the atrium crowd and the hall trigger.
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 12, 15, -205.25, 0, -160, 1.55, bahamut.zone.MERCHANTS_WARD)
        return
    elseif classId == bahamut.enpcClass.SANDS_EXIT_DOOR then
        -- The door class asks the client's own move question before it moves anyone,
        -- and this route answers ahead of the door template, so the ask is replayed here.
        if not quest:askDoorMove(player) then
            return
        end

        player:endEvent()
        if player:getZoneId() == bahamut.zone.PEASANTS_WARD then
            -- The ward copy's exit leaves by the Gridania archway.
            getWorldManager():changeZone(player, nil, 0, 15, -180, 22, -1408, 1.5, bahamut.zone.GRIDANIA_206)
        else
            getWorldManager():changeZone(player, nil, 0, 15, uldahStreet.x, uldahStreet.y, uldahStreet.z, uldahStreet.rot, bahamut.zone.ULDAH)
        end

        return
    elseif classId == bahamut.enpcClass.OFFICE_WEST_DOOR then
        if not quest:askDoorMove(player) then
            return
        end

        player:endEvent()
        -- The ward hall's office floor is 1.5, the Sands' 1.2 (client layouts prv_f0_mlt01 and prv_w0_mlt01).
        local officeY = player:getZoneId() == bahamut.zone.PEASANTS_WARD and 1.5 or 1.2
        getWorldManager():warpToPosition(player, -126.2, officeY, -160, 1.6)
        return
    elseif classId == bahamut.enpcClass.OFFICE_EAST_DOOR then
        if not quest:askDoorMove(player) then
            return
        end

        player:endEvent()
        getWorldManager():warpToPosition(player, -142.75, 1, -160, -1.6)
        return
    elseif classId == bahamut.enpcClass.SANDS_HALL_TRIGGER and (sequence == 10 or sequence == 20) then
        startAssembly(player, activeQuest, sequence)
        return
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- The element is bahamut's choice: retail shows a different one per character and no rule.
-- Specs stub this.
quest.rollElement = function()
    return math.random(1, 6)
end

-- The quest-offer widget plays inside man30400 (2M1R1Xi3OHc 00:00:59.5), and pES returns its answer.
local function hedynOfferOnTalk(player, activeQuest)
    local answer = quest:delegateCompanion(player, activeQuest, 'pES')
    if answer ~= 1 and answer ~= true then
        return false
    end

    player:endEvent()
    activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        return true
    end

    if getElement(activeQuest) == 0 then
        activeQuest:setCounter(quest.counters.element, quest.rollElement())
    end

    local result = quest:transition(player,
        {
            milestone = 'consortium:accept',
            prog = { from = 0, to = 1 },
            journal = { phase = 0 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(player:getQuest(quest.questId))
    end

    return true
end

-- pE10 says row 306 in a talk turn it never closes, then plays man30410 with no warp.
local function hedynDeliveryOnTalk(player, activeQuest)
    quest:delegateCompanion(player, activeQuest, 'pE10')
    player:endEvent()
    activeQuest = player:getQuest(quest.questId)
    if activeQuest == nil then
        return
    end

    -- Retail glows the pearl before the journal update (GF6LZnzhPRM 00:08:08).
    activeQuest:newNpcLsMsg(bahamut.npcLinkshell.ASHCROWN_CONSORTIUM)
    quest:advanceTo(player, 10, 'crystals:delivered')
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if sequence == 0 and not isLevelMet(player) then
        -- Below level 34 Man304 answers nothing.
    elseif sequence == 0 and classId == bahamut.enpcClass.HEDYN then
        if hedynOfferOnTalk(player, activeQuest) then
            return
        end
    elseif sequence == 5 and classId == bahamut.enpcClass.HEDYN then
        hedynDeliveryOnTalk(player, activeQuest)
        return
    else
        delegateChatter(player, activeQuest, activeQuest:getPhase(), classId)
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- Tataru's reselect topic lists outside the pre-briefing copy; the atrium lines
-- play only in level 12, where no topic lists, so this quest never joins her list.
quest.isTalkTopicOffered = function(player, activeQuest, npc)
    return npc:getActorClassId() ~= bahamut.enpcClass.TATARU
end

-- One handler serves the five points; the section keys each by its spawn unique id.
local function silvertearSoilOnTrigger(player, activeQuest, point)
    local drainVar = 'DrainUntil' .. point
    if quest:getFlag(activeQuest, 'Collected' .. point) then
        -- A collected point's talk is off; a stale talk only closes.
        player:endEvent()
        return
    end

    if not quest:getFlag(activeQuest, 'Buried' .. point) then
        -- The client script never says row 489; retail prints it as a system line from 2011-01-31 on.
        player:sendGameMessage(activeQuest, textId.SOIL_HERE_ESPECIALLY_WARM_OPTIMAL, bahamut.messageType.SYSTEM)
        if quest:delegate(player, activeQuest, 'processEvent000_20') ~= 1 then
            player:endEvent()
            return
        end

        activeQuest = player:getQuest(quest.questId)
        if activeQuest == nil then
            player:endEvent()
            return
        end

        local element = getElement(activeQuest)
        local crystals = player:getItemPackage(bahamut.inventoryLocation.CURRENCY)
        -- removeItem is a silent no-op when the player is short, so possession is tested first.
        if not crystals:hasItem(elementCrystals[element]) then
            -- The client's processEvent000_22 calls an undefined worldMaster.tell, so the server
            -- prints row 494 itself; $E8(1) is the element.
            player:sendGameMessage(activeQuest, textId.NO_ELEMENT_CRYSTALS_TO_BURY, bahamut.messageType.SYSTEM,
                element)
            player:endEvent()
            return
        end

        crystals:removeItem(elementCrystals[element], 1)
        quest:setFlag(activeQuest, 'Buried' .. point, true)
        -- 300 s from this point's own bury, a calibration inside the 254-315 s window (GF6LZnzhPRM, s9-AyDMkBZo).
        quest:setCharVar(player, drainVar, player:getServerTime() + 300)
        player:endEvent()
        activeQuest:updateENpcs()
        return
    end

    if player:getServerTime() < quest:getCharVar(player, drainVar) then
        player:sendGameMessage(activeQuest, textId.CRYSTAL_BURIED_HERE_HAS_YET, bahamut.messageType.SYSTEM)
        player:endEvent()
        return
    end

    -- A plain obtain line per collect and no count (GF6LZnzhPRM 00:06:30).
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM, bahamut.messageType.SYSTEM,
        bahamut.item.UNASPECTED_CRYSTAL)
    local collected = activeQuest:getCounter(quest.counters.crystals) + 1
    activeQuest:setCounter(quest.counters.crystals, collected)
    quest:setFlag(activeQuest, 'Collected' .. point, true)
    quest:setFlag(activeQuest, 'Buried' .. point, false)
    quest:setCharVar(player, drainVar, 0)
    if collected < 5 then
        player:endEvent()
        activeQuest:updateENpcs()
        return
    end

    -- 000_21 is the client's empty stub for this beat, kept for parity; a start slice that
    -- completes may transition without a client round trip.
    quest:delegate(player, activeQuest, 'processEvent000_21')
    player:endEvent()
    quest:advanceTo(player, 5, 'crystals:gathered')
end

local function newSoilPointRoute(point)
    return
    {
        onTrigger = function(player, npc, activeQuest)
            silvertearSoilOnTrigger(player, activeQuest, point)
        end,
    }
end

-- The content director's notice arms the loading veil; questBaseRewardSeting lifts it.
quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.FOREVER_TAKEN)
    if activeQuest == nil then
        return
    end

    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    activeQuest = player:getQuest(bahamut.quest.mainScenario.FOREVER_TAKEN)
    if activeQuest ~= nil and quest:getProg(player) == 20 then
        -- The content group skips the zone-in derive, so the rows are derived here.
        activeQuest:updateENpcs()
    end
end

-- man30430 fades in after a warp, so the exit to public Ul'dah is that warp and
-- the after-warp notice pays on landing (GF6LZnzhPRM 00:12:32.7 to 00:12:42.7).
local function pathCompanionOnTrigger(player, npc, activeQuest)
    quest:delegateCompanion(player, activeQuest, 'pE30')
    player:endEvent()
    if quest:advanceTo(player, 25, 'minfilia:pressed') ~= 'applied' then
        return
    end

    quest:setFlag(player, 'RewardSceneSeen', true)
    player:getZone():contentFinished()
    -- The warp leaves zone 181, so the notice director is minted where it lands.
    quest:kickNoticeDirector(player, { zoneId = bahamut.zone.ULDAH })
    getWorldManager():changeZone(player, nil, 0, 15, uldahStreet.x, uldahStreet.y, uldahStreet.z, uldahStreet.rot, bahamut.zone.ULDAH)
end

-- sqrwa goes before the completion, which clears the handle a queued
-- delegate carries; neither caller runs under a recorded completion.
local function payReward(player, activeQuest)
    -- The linkshell outlives the quest row, so an unread summons must end before the completion.
    activeQuest:endOfNpcLsMsgs()
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = 25, to = 26 },
            journal = { phase = 25 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        -- Man308's offer plays in the Gold Court and its companion pearl rides this grant, so the
        -- payout hands the story on silently (5bcdxpR9cIs 00:01:03 shows no add line).
        quest:completeAndStartSequel(player, bahamut.quest.mainScenario.LORD_ERRANT, true)
    end
end

quest.afterWarpDirector = 'AfterQuestWarpDirector'

quest.onNotice = function(player, activeQuest, target)
    if quest:getProg(player) == 25 and quest:getFlag(activeQuest, 'RewardSceneSeen') then
        dismissNowLoadingVeil(player, activeQuest)
        -- The veil lift parks, and a park can outlive its handle.
        activeQuest = player:getQuest(bahamut.quest.mainScenario.FOREVER_TAKEN)
        if activeQuest ~= nil then
            -- The later build's order: 2011-10 releases the duty before the reward (GF6LZnzhPRM 00:12:37.7,
            -- 00:12:42.7); the 2011-01 build prints it after the completion line (_oGL2guju-Y 00:01:50.967).
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
            payReward(player, activeQuest)
        end
    end

    player:endEvent()
end

-- A notice lost on the way out leaves the reward unpaid; Minfilia pays it in the level-12 copy.
local function minfiliaFallbackOnTrigger(player, npc, activeQuest)
    payReward(player, activeQuest)
    player:endEvent()
end

quest.sections =
{
    -- The five Mor Dhona points, spawned under these unique ids (sql/actor_spawn_locations.sql rows 3066-3070).
    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.MOR_DHONA] =
        {
            ['Man304_Soil_1'] = newSoilPointRoute(1),
            ['Man304_Soil_2'] = newSoilPointRoute(2),
            ['Man304_Soil_3'] = newSoilPointRoute(3),
            ['Man304_Soil_4'] = newSoilPointRoute(4),
            ['Man304_Soil_5'] = newSoilPointRoute(5),
        },
    },

    -- The assembly: the companion spawned by the content script.
    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Path_Companion'] =
            {
                onTrigger = pathCompanionOnTrigger,
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 25
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Man300_Ws_Minfilia'] = { onTrigger = minfiliaFallbackOnTrigger },
        },
    },
}

return quest
