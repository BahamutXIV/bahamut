-----------------------------------
-- Quest: Fade to White
-- Quest ID: 110013
-- Quest Actor: Man200
-- Wiki: https://bahamut.miraheze.org/wiki/Fade_to_White
-- Seq 0: Tataru's welcome inside the Waking Sands
-- Seq 5: Minfilia's audience in the Solar
-- Seq 10: Minfilia's invitation to walk the Path
-- Seq 20: Tataru's register and the path companion
-- Seq 25: waiting on the Path of the Twelve linkpearl
-- Seq 27: naming the companion and Momodi's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.FADE_TO_WHITE, 'Quest/QuestDirectorEventMan20001')

quest.flags =
{
    CompanionNamed = 0,
    RegisterOpened = 1,
}

quest.rewards =
{
    -- 6500 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/
    -- quest-exp-rewards.csv row 110013, and 45000 gil per the client's
    -- quest_new_reward.csv row 110013. Two 2010-era captures read 60000 gil
    -- (dO9iQjZVKx0 00:06:48.275, wq5tJVjwygg 00:03:36.767), which is the same
    -- sheet's gil for the next quest, 110014.
    ['completion:event'] = { exp = 6500, gil = 45000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        (player:hasCompletedQuest(bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET) or
            player:hasCompletedQuest(bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS) or
            player:hasCompletedQuest(bahamut.quest.mainScenario.CALAMITY_COMETH))
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 27 and quest:getFlag(player, 'CompanionNamed')
end

-- The naming duty spawns a single scene actor; no combat.
quest.contentAreas =
{
    naming =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man20001',
        content = 'SimpleContent30080',
        contentZoneId = bahamut.zone.MERCHANTS_WARD,
        from = 'currentArea',
    },
}

-- SEQ_000 and SEQ_005: the Waking Sands crowd before the Path is joined.
local sandsCrowdEarlyChatter =
{
    [bahamut.enpcClass.TATARU] = 'processEvent000_2',
    [bahamut.enpcClass.SERANELIEN] = 'processEvent000_3',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent000_4',
    [bahamut.enpcClass.NENEKANI] = 'processEvent000_5',
    [bahamut.enpcClass.GODFREY] = 'processEvent000_6',
    [bahamut.enpcClass.FENANA] = 'processEvent000_7',
    [bahamut.enpcClass.NONORU] = 'processEvent000_8',
    [bahamut.enpcClass.CHAPEAUED_CHAP] = 'processEvent000_9',
    [bahamut.enpcClass.ROUGH_SPOKEN_FELLOW] = 'processEvent000_10',
    [bahamut.enpcClass.LOAM_SCENTED_LADY] = 'processEvent000_11',
    [bahamut.enpcClass.SOFTHEARTED_SEPTUAGENARIAN] = 'processEvent000_12',
    [bahamut.enpcClass.INDIGO_EYED_ARCHER] = 'processEvent000_13',
    [bahamut.enpcClass.BARRATROUS_BUCCANEER] = 'processEvent000_14',
    [bahamut.enpcClass.UNCOMFORTABLE_BRUTE] = 'processEvent000_15',
    [bahamut.enpcClass.RED_SHOED_RASCAL] = 'processEvent000_16',
    [bahamut.enpcClass.ABSTRACTED_GLADIATOR] = 'processEvent000_17',
    [bahamut.enpcClass.SATZFLOH] = 'processEvent000_18',
    [bahamut.enpcClass.PERCEVAINS] = 'processEvent000_19',
    [bahamut.enpcClass.UNA_TAYUUN] = 'processEvent000_20',
}

-- SEQ_010 and later: the same crowd stepped to its 020 line. The client
-- defines processEvent020_2 through 020_14 only, so the six walkers it leaves
-- out keep answering their 000 line at every phase.
local sandsCrowdLaterChatter =
{
    [bahamut.enpcClass.TATARU] = 'processEvent020_2',
    [bahamut.enpcClass.SERANELIEN] = 'processEvent020_3',
    [bahamut.enpcClass.SAHJA_ZHWAN] = 'processEvent020_4',
    [bahamut.enpcClass.NENEKANI] = 'processEvent020_5',
    [bahamut.enpcClass.FENANA] = 'processEvent020_6',
    [bahamut.enpcClass.GODFREY] = 'processEvent020_7',
    [bahamut.enpcClass.NONORU] = 'processEvent000_8',
    [bahamut.enpcClass.CHAPEAUED_CHAP] = 'processEvent000_9',
    [bahamut.enpcClass.ROUGH_SPOKEN_FELLOW] = 'processEvent000_10',
    [bahamut.enpcClass.LOAM_SCENTED_LADY] = 'processEvent020_8',
    [bahamut.enpcClass.SOFTHEARTED_SEPTUAGENARIAN] = 'processEvent020_9',
    [bahamut.enpcClass.INDIGO_EYED_ARCHER] = 'processEvent020_10',
    [bahamut.enpcClass.BARRATROUS_BUCCANEER] = 'processEvent020_11',
    [bahamut.enpcClass.UNCOMFORTABLE_BRUTE] = 'processEvent020_12',
    [bahamut.enpcClass.RED_SHOED_RASCAL] = 'processEvent020_13',
    [bahamut.enpcClass.ABSTRACTED_GLADIATOR] = 'processEvent020_14',
    [bahamut.enpcClass.SATZFLOH] = 'processEvent000_18',
    [bahamut.enpcClass.PERCEVAINS] = 'processEvent000_19',
    [bahamut.enpcClass.UNA_TAYUUN] = 'processEvent000_20',
}

-- Every line here answers in place and never moves the journal. Tataru owns
-- the story from SEQ_020 on, so her later phases answer ahead of this table.
local chatterByPhase =
{
    [0] = sandsCrowdEarlyChatter,
    [5] = sandsCrowdEarlyChatter,
    [10] = sandsCrowdLaterChatter,
    [20] = sandsCrowdLaterChatter,
    [25] = sandsCrowdLaterChatter,
    [27] = sandsCrowdLaterChatter,
}

local sandsCrowd =
{
    bahamut.enpcClass.SERANELIEN,
    bahamut.enpcClass.SAHJA_ZHWAN,
    bahamut.enpcClass.NENEKANI,
    bahamut.enpcClass.GODFREY,
    bahamut.enpcClass.FENANA,
    bahamut.enpcClass.NONORU,
    bahamut.enpcClass.CHAPEAUED_CHAP,
    bahamut.enpcClass.ROUGH_SPOKEN_FELLOW,
    bahamut.enpcClass.LOAM_SCENTED_LADY,
    bahamut.enpcClass.SOFTHEARTED_SEPTUAGENARIAN,
    bahamut.enpcClass.INDIGO_EYED_ARCHER,
    bahamut.enpcClass.BARRATROUS_BUCCANEER,
    bahamut.enpcClass.UNCOMFORTABLE_BRUTE,
    bahamut.enpcClass.RED_SHOED_RASCAL,
    bahamut.enpcClass.ABSTRACTED_GLADIATOR,
    bahamut.enpcClass.SATZFLOH,
    bahamut.enpcClass.PERCEVAINS,
    bahamut.enpcClass.UNA_TAYUUN,
}

local function appendSandsCrowd(enpcs)
    for _, enpc in ipairs(sandsCrowd) do
        enpcs[#enpcs + 1] = enpc
    end

    return enpcs
end

local isInWakingSands = quest:inZone(bahamut.zone.MERCHANTS_WARD)
local isOutOfWakingSands = quest:outOfZone(bahamut.zone.MERCHANTS_WARD)

local isCompanionNamed = quest:flagCheck('CompanionNamed')
local isCompanionUnnamed = quest:flagCheck(nil, 'CompanionNamed')

quest.phases =
{
    [0] =
    {
        enpcs = appendSandsCrowd(
            {
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.HIDE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
            }),

        markers =
        {
            { marker = bahamut.journalMarker.fadeToWhite.MINFILIA,        when = isInWakingSands },
            { marker = bahamut.journalMarker.fadeToWhite.MARKET_ENTRANCE, when = isOutOfWakingSands },
        },
    },

    -- The Solar scene played on the way in, so the west door only walks the
    -- player back and forth from here on.
    [5] =
    {
        enpcs = appendSandsCrowd(
            {
                { enpc = bahamut.enpcClass.MINFILIA,         icon = bahamut.questIcon.MAP },
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
            }),

        markers =
        {
            { marker = bahamut.journalMarker.fadeToWhite.MINFILIA,        when = isInWakingSands },
            { marker = bahamut.journalMarker.fadeToWhite.MARKET_ENTRANCE, when = isOutOfWakingSands },
        },
    },

    [10] =
    {
        enpcs = appendSandsCrowd(
            {
                { enpc = bahamut.enpcClass.MINFILIA,         icon = bahamut.questIcon.MAP },
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.OFFICE_WEST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.OFFICE_EAST_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,  icon = bahamut.questIcon.NONE, talk = false, push = true },
            }),

        markers =
        {
            { marker = bahamut.journalMarker.fadeToWhite.MINFILIA_DECISION, when = isInWakingSands },
            { marker = bahamut.journalMarker.fadeToWhite.MARKET_ENTRANCE,   when = isOutOfWakingSands },
        },
    },

    [20] =
    {
        enpcs = appendSandsCrowd(
            {
                { enpc = bahamut.enpcClass.TATARU,          icon = bahamut.questIcon.MAP },
                bahamut.enpcClass.MINFILIA,
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR, icon = bahamut.questIcon.NONE, talk = false, push = true },
            }),

        markers =
        {
            { marker = bahamut.journalMarker.fadeToWhite.TATARU,          when = isInWakingSands },
            { marker = bahamut.journalMarker.fadeToWhite.MARKET_ENTRANCE, when = isOutOfWakingSands },
        },
    },

    -- The pearl carries this phase and the journal names no destination, so
    -- the guild trigger is the only thing the client is pointed at.
    [25] =
    {
        enpcs = appendSandsCrowd(
            {
                bahamut.enpcClass.TATARU,
                { enpc = bahamut.enpcClass.PATH_PEARL_GUILD_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR,          icon = bahamut.questIcon.NONE, talk = false, push = true },
            }),
    },

    -- One phase, two visible states: Tataru holds the duty until the companion
    -- is named, then Momodi holds the turn-in and Tataru answers in place.
    [27] =
    {
        enpcs = appendSandsCrowd(
            {
                { enpc = bahamut.enpcClass.MOMODI,          icon = bahamut.questIcon.PLATE, when = isCompanionNamed },
                { enpc = bahamut.enpcClass.TATARU,          icon = bahamut.questIcon.MAP,   when = isCompanionUnnamed },
                { enpc = bahamut.enpcClass.SANDS_EXIT_DOOR, icon = bahamut.questIcon.NONE,  talk = false,             push = true },
            }),

        markers =
        {
            { marker = bahamut.journalMarker.fadeToWhite.MOMODI, when = isCompanionNamed },
            -- The naming duty's private area sits inside the Waking Sands zone,
            -- so the marker drops on the area handle, not on the zone id.
            {
                marker = bahamut.journalMarker.fadeToWhite.TATARU,
                when = function(player, prog, activeQuest)
                    return isCompanionUnnamed(player, prog, activeQuest) and
                        isInWakingSands(player) and player:getPrivateArea() == nil
                end,
            },
            {
                marker = bahamut.journalMarker.fadeToWhite.MARKET_ENTRANCE,
                when = function(player, prog, activeQuest)
                    return isCompanionUnnamed(player, prog, activeQuest) and isOutOfWakingSands(player)
                end,
            },
        },
    },
}

-- No companion exists before SEQ_020, so these scenes carry the client's own
-- placeholder identity and only the home town in the last slot is the player's.
local function delegatePlaceholder(player, owner, eventName)
    return quest:delegate(player, owner, eventName, '???', 1, 1, 1, player:getInitialTown())
end

-- Once a companion is chosen its identity rides every scene. The nickname is
-- an argument because the player handle's copy is frozen for the hook, so a
-- read taken after setSNpcNickname would still answer the old name.
local function delegateCompanion(player, activeQuest, eventName, nickname)
    return quest:delegate(player, activeQuest, eventName,
        nickname or player:getSNpcNickname(), player:getSNpcSkin(),
        player:getSNpcPersonality(), player:getSNpcCoordinate(), player:getInitialTown())
end

quest.onStart = quest:startHook()

-- Offered from any one of the three leg-04 city quests at level, and kept for
-- a holder or a finisher so the Waking Sands stay reachable from the menu.
quest.isMerchantWardsOffered = function(player)
    local legQuestDone = player:hasCompletedQuest(bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET) or
        player:hasCompletedQuest(bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS) or
        player:hasCompletedQuest(bahamut.quest.mainScenario.CALAMITY_COMETH)
    local questKnown = player:hasQuest(bahamut.quest.mainScenario.FADE_TO_WHITE) or
        player:hasCompletedQuest(bahamut.quest.mainScenario.FADE_TO_WHITE)
    return questKnown or (quest:meetsLevelRequirement(player) and legQuestDone)
end

-- The market ward menu owns the choice loop, so acceptance stays behind the
-- entrance template; the template calls this hook by name and only runs its
-- own warp when it returns false. The entrance is never armed as a quest push
-- row: a holder keeps the ward menu, whose Merchant Wards option walks them in.
quest.onMerchantWardsEntry = function(player)
    if player:hasQuest(bahamut.quest.mainScenario.FADE_TO_WHITE) or
        player:hasCompletedQuest(bahamut.quest.mainScenario.FADE_TO_WHITE) then
        return false
    end

    delegatePlaceholder(player, getStaticActor('Man200'), 'pE00')
    -- A full journal still answers true, so the template does not warp.
    if player:addQuest(bahamut.quest.mainScenario.FADE_TO_WHITE, true) == false then
        return true
    end

    quest.onStart(player, player:getQuest(bahamut.quest.mainScenario.FADE_TO_WHITE))
    bahamut.teleport.to(player, bahamut.teleport.id.MERCHANTS_WARD, bahamut.spawn.NO_ANIM)
    return true
end

-- The west office door is the Solar's own entrance: the first push plays the
-- audience scene and steps the journal, later pushes only walk the player in.
local function officeWestDoorOnPush(player, activeQuest, sequence)
    -- The door class asks the client's own move question before it moves anyone,
    -- and this route answers ahead of the door template, so the ask is replayed
    -- here. A declined ask closes the window where the player stands.
    if not quest:askDoorMove(player) then
        return
    end

    if sequence == 0 then
        delegatePlaceholder(player, activeQuest, 'pE10')
        player:endEvent()
        quest:advanceTo(player, 5, 'solar:audience')
    else
        player:endEvent()
    end

    getWorldManager():warpToPosition(player, -126.200, 1.200, -160.000, 1.600)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if classId == bahamut.enpcClass.SANDS_EXIT_DOOR then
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
    elseif sequence == 25 and classId == bahamut.enpcClass.PATH_PEARL_GUILD_TRIGGER then
        -- Tataru rings from a guild desk; the read is what moves the journal.
        activeQuest:newNpcLsMsg(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
        player:endEvent()
        return
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

-- The class ask on the Man200 actor: the held quest while it runs, the
-- static actor once it is completed. The client answers the chosen preset's
-- actor class id, or -1 on a cancel.
local function selectPathCompanion(player, owner, eventName)
    local companionClassId = quest:delegate(player, owner, eventName)
    if companionClassId == nil or companionClassId == -1 then
        return nil
    end

    player:setSNpc(companionClassId)
    return companionClassId
end

-- Tataru's register: the first talk runs the whole introduction and a talk
-- after a cancel resumes at the class question.
local function registerPathCompanion(player, activeQuest)
    local eventName = 'processSnpcSelect'
    if quest:getFlag(activeQuest, 'RegisterOpened') then
        eventName = 'processSnpcReselect'
    end

    quest:setFlag(activeQuest, 'RegisterOpened', true)

    if selectPathCompanion(player, activeQuest, eventName) == nil then
        return false
    end

    player:grantNpcLinkshell(bahamut.npcLinkshell.PATH_OF_THE_TWELVE)
    return quest:advanceTo(player, 25, 'path:companion') == 'applied'
end

-- Minfilia's briefing copy of the Sands (zone 181 PrivateAreaMasterPast level
-- 12). Retail talk to Tataru there opens no topic list before the briefing and
-- the two-row list after it (OWDtEYiAsrY 00:00:12 vs 00:02:56).
local function isInPreBriefingSands(player)
    if player:getZoneId() ~= bahamut.zone.MERCHANTS_WARD then
        return false
    end

    local area = player:getPrivateArea()
    return area ~= nil and area.name == 'PrivateAreaMasterPast' and area.type == 12
end

-- Trl0l3 (110144 "Selecting a Different Path Companion") in client order:
-- Tataru's lead-in, Man200's class ask, the rename, then her closing line.
-- Trl0l3 ships no decline scene, so a cancelled class ask only ends the talk,
-- and a cancelled rename keeps the old name.
local function reselectPathCompanion(player, npc)
    local reselect = getStaticActor('Trl0l3')
    quest:delegate(player, reselect, 'processSnpcReselectEvent001')
    if selectPathCompanion(player, getStaticActor('Man200'), 'processSnpcReselect') == nil then
        player:endEvent()
        return
    end

    local nickname = quest:delegate(player, reselect, 'processSnpcReName')
    if type(nickname) == 'string' and nickname ~= '' then
        player:setSNpcNickname(nickname)
    end

    quest:delegate(player, reselect, 'processSnpcReselectEvent002')
    player:endEvent()
end

bahamut.questDispatch.registerTopic(
    {
        actorClassId = bahamut.enpcClass.TATARU,
        staticActor = 'Trl0l3',
        check = function(player)
            return player:hasCompletedQuest(bahamut.quest.mainScenario.FADE_TO_WHITE) and
                not isInPreBriefingSands(player)
        end,
        onTrigger = reselectPathCompanion,
    })

-- SEQ_027 before naming: Tataru asks, then hands the player to the naming
-- content area on the warp flush.
local function startNamingDuty(player, activeQuest)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 then
        player:endEvent()
        return
    end

    delegateCompanion(player, activeQuest, 'pE050')
    player:endEvent()

    quest:enterContent(player, 'naming', { x = -200.262, y = 0.000, z = -159.890, rot = -1.568 })
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if sequence == 5 and classId == bahamut.enpcClass.MINFILIA then
        -- pE20 answers 1 once the Echo is recounted and 0 when it is not.
        if delegatePlaceholder(player, activeQuest, 'pE20') == 1 then
            advanced = quest:advanceTo(player, 10, 'solar:echo') == 'applied'
        end
    elseif sequence == 10 and classId == bahamut.enpcClass.MINFILIA then
        -- pE25 answers 2 on a refusal; the Path only asks again, so the
        -- journal stays where it is.
        if delegatePlaceholder(player, activeQuest, 'pE25') == 1 then
            player:endEvent()
            quest:advanceTo(player, 20, 'path:joined')
            getWorldManager():warpToPosition(player, -142.750, 1.000, -160.000, -1.600)
            return
        end
    elseif sequence == 20 and classId == bahamut.enpcClass.TATARU then
        advanced = registerPathCompanion(player, activeQuest)
    elseif sequence == 25 and classId == bahamut.enpcClass.TATARU then
        quest:delegate(player, activeQuest, 'processEvent040_2')
    elseif sequence == 27 and classId == bahamut.enpcClass.TATARU then
        if not quest:getFlag(activeQuest, 'CompanionNamed') then
            startNamingDuty(player, activeQuest)
            return
        end

        delegateCompanion(player, activeQuest, 'pE050_2')
    elseif sequence == 27 and classId == bahamut.enpcClass.MOMODI then
        -- Momodi is armed for her plate before the companion is named; the
        -- hook route swallows her talk, so her guild menu is replayed here.
        bahamut.cityGuides.talk(player, 'Momodi')
    else
        quest:delegateChatter(player, activeQuest, classId, chatterByPhase[sequence])
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

-- Hand written rather than declared: the read quest.npcLsFlow synthesizes is
-- gated on linkshell 1, and the Path of the Twelve is its own linkshell row.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    local advanced = false
    if from == bahamut.npcLinkshell.PATH_OF_THE_TWELVE then
        local sequence = quest:getProg(player)
        if sequence == 25 or sequence == 27 then
            player:sendGameMessageLocalizedDisplayName(
                activeQuest,
                bahamut.questText.fadeToWhite.GREETINGS_BEAR_GOOD_TIDINGS_LADY,
                bahamut.messageType.NPC_LINKSHELL,
                bahamut.displayName.TATARU)
            activeQuest:endOfNpcLsMsgs()

            if sequence == 25 then
                advanced = quest:advanceTo(player, 27, 'linkshell:027') == 'applied'
            end
        end
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

-- The client macro reads parameter 2 numerically to swap journal row 199 for
-- 200, and parameter 3 to pick row 196's home city variant.
quest.getJournalInformation = function(player, activeQuest)
    return quest:getFlag(activeQuest, 'CompanionNamed') and 1 or 0,
        player:getInitialTown(), 0, 0, 0, player:getSNpcNickname()
end

-- Every park can outlive its handle, so each waiter step resolves the quest
-- again and stops unless the companion is still named at prog 27.
local function refreshNamedQuest(player)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.FADE_TO_WHITE)
    if activeQuest == nil or quest:getProg(player) ~= 27
        or not quest:getFlag(activeQuest, 'CompanionNamed') then
        return nil
    end

    return activeQuest
end

-- The director's kicked notice arms the client's loading veil; the delegate
-- dismisses it, and the waiter owns the unbinding and the ride back once the
-- heartbeat reports the name.
quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.FADE_TO_WHITE)
    if activeQuest == nil then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'questBaseRewardSeting')

    player:endEvent()
    waitForSignal('companionNamed')

    if refreshNamedQuest(player) == nil then
        return
    end

    wait(2)
    if refreshNamedQuest(player) == nil then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    activeQuest = refreshNamedQuest(player)
    if activeQuest == nil then
        return
    end

    -- Inside a content group the zone-in derive is skipped, so refresh here.
    activeQuest:updateENpcs()
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, -200.262, 0.000, -159.890, 0.000, bahamut.zone.MERCHANTS_WARD)
end

-- Naming arms the flag; the content heartbeat raises companionNamed and the
-- director waiter unbinds and returns the player.
local function pathCompanionOnTrigger(player, npc, activeQuest)
    local nickname = quest:delegate(player, activeQuest, 'pEN', player:getSNpcPersonality())
    -- Naming is the only way out of the duty, so a cancelled widget leaves
    -- the player inside to try again.
    if nickname == nil or nickname == '' then
        player:endEvent()
        return
    end

    player:setSNpcNickname(nickname)
    delegateCompanion(player, activeQuest, 'pE055', nickname)
    quest:setFlag(activeQuest, 'CompanionNamed', true)
    player:endEvent()
end

local completeAtMomodi = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 30 },
        journal = { phase = 30 },
    })

local function momodiTurnInOnFinish(player, npc, activeQuest)
    -- Apply the transition only after the reward dialog resumes.
    quest:delegate(player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if completeAtMomodi(player, npc, activeQuest) ~= 'applied' then
        return
    end

    -- The client ships no accept scene for the sequel and its opener is a
    -- Waking Sands entry line, so this turn-in is its only route in.
    quest:completeAndStartSequel(player, bahamut.quest.mainScenario.TOGETHER_WE_STAND)
end

quest.sections =
{
    -- The naming duty: talking to the freshly spawned companion inside the
    -- content area names it; the director waiter then unbinds the duty and
    -- rides the player back out. The key folds to the spawn's own unique id,
    -- so it is written the way the instance spawns it.
    {
        check = function(player, prog, activeQuest)
            return prog == 27 and not quest:getFlag(activeQuest, 'CompanionNamed')
        end,

        [bahamut.zone.MERCHANTS_WARD] =
        {
            ['Path_Companion'] = { onTrigger = pathCompanionOnTrigger },
        },
    },

    -- Momodi pays the tale out at the Quicksand, the shape Baderon and
    -- Miounne use. ACTIVE clears Cutthroat Prices' DEFAULT on this bucket.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 27 and quest:getFlag(activeQuest, 'CompanionNamed')
        end,

        [bahamut.zone.ULDAH] =
        {
            -- The reward scene carries the companion identity, so the progress
            -- action builds per talk instead of at declare time.
            ['Momodi'] =
            {
                onTrigger = function(player, npc, activeQuest)
                    return quest:progressEvent('pE060',
                        player:getSNpcNickname(), player:getSNpcSkin(),
                        player:getSNpcPersonality(), player:getSNpcCoordinate(),
                        player:getInitialTown())
                end,
            },

            onFinish =
            {
                ['pE060'] = momodiTurnInOnFinish,
            },
        },
    },
}

return quest
