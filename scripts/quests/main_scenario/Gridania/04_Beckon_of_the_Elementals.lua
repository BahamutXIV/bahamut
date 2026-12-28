-----------------------------------
-- Quest: Beckon of the Elementals
-- Quest ID: 110008
-- Quest Actor: Man2g0
-- Wiki: https://bahamut.miraheze.org/wiki/Beckon_of_the_Elementals
-- Seq 65535: offered by Miounne
-- Seq 0: Nonolato's briefing
-- Seq 3: the Quiver's Hold echo and O-App-Pesi's ranging prompt
-- Seq 4: the Spirit of the Wood duty
-- Seq 5: A'naidjaa at the Oak Atrium
-- Seq 10: Miounne's linkpearl after the atrium
-- Seq 15: Soileine at Stillglade Fane
-- Seq 20: the fane exterior echo
-- Seq 25: the fane interior and Fye
-- Seq 30: Miounne's linkpearl from the fane
-- Seq 35: the amphitheatre entry
-- Seq 40: the festival and Fye
-- Seq 45: the echo in the wood
-- Seq 60: Miounne's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS, 'Quest/QuestDirectorMan2g001')

quest.flags =
{
    FyeMet = 0,
}

quest.rewards =
{
    -- 30000 gil + 500 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/
    -- quest-walkthroughs.csv row 110008, whose reward_patch_notes records the experience as added
    -- in patch 1.18; Parley is the client's own reward slot 4 for this quest, kind 302 payload
    -- 29497 in quest_new_reward.csv row 110008.
    ['completion:event'] = { exp = 500, gil = 30000, commands = { bahamut.command.PARLEY } },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.WHISPERS_IN_THE_WOOD)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 60
end

quest.contentAreas =
{
    spiritOfTheWood =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Man2g001',
        content = 'SimpleContentMan2g001',
        contentZoneId = bahamut.zone.WEST_SHROUD,
        from = 'currentArea',
    },
}

local npcLsMsgs =
{
    { 65,  66,  67 },       -- SEQ_010: directions after the ranging cutscene
    { 112, 113, 114, 115 }, -- SEQ_030: the farewell report from the fane
}

-- A pearl call is readable at the phase that armed it and at the phase its read
-- advances to, so both phases select the same pack.
local npcLsPackByPhase =
{
    [10] = 1,
    [15] = 1,
    [30] = 2,
    [35] = 2,
}

local npcLsAdvance =
{
    [10] = { to = 15, milestone = 'linkshell:015' },
    [30] = { to = 35, milestone = 'linkshell:035' },
}

-- Miounne restates the standing objective in person; each line is the spoken
-- twin of the pearl call or cutscene that covers the same stretch of the story.
local miounneReminders =
{
    [0] = 'processEvent005_2',
    [3] = 'processEvent1000_1',
    [4] = 'processEvent1000_1',
    [5] = 'processEvent010_2',
    [10] = 'processEvent020_2',
    [15] = 'processEvent020_2',
    [20] = 'processEvent020_2',
    [25] = 'processEvent020_2',
    [30] = 'processEvent050_2',
    [35] = 'processEvent050_2',
    [40] = 'processEvent050_2',
    [45] = 'processEvent050_2',
}

local cnjGuildChatter =
{
    [bahamut.enpcClass.SOILEINE_ECHO] = 'processEvent030_2',
    [bahamut.enpcClass.DISQUIETED_LANCER] = 'processEvent030_3',
    [bahamut.enpcClass.DISCONCERTED_CONJURER] = 'processEvent030_4',
    [bahamut.enpcClass.WISE_LOOKING_CONJURER] = 'processEvent030_5',
    [bahamut.enpcClass.ENIGMATIC_CONJURER] = 'processEvent030_6',
    [bahamut.enpcClass.SILKY_HAIRED_CONJURER] = 'processEvent030_7',
    [bahamut.enpcClass.ENTHUSIASTIC_ARCHER] = 'processEvent030_8',
    [bahamut.enpcClass.EMBITTERED_ARCHER] = 'processEvent030_9',
}

local fyeRoomChatter =
{
    [bahamut.enpcClass.SOILEINE_ECHO] = 'processEvent030_2',
    [bahamut.enpcClass.ENIGMATIC_CONJURER] = 'processEvent030_6',
    [bahamut.enpcClass.SILKY_HAIRED_CONJURER] = 'processEvent040_2',
    [bahamut.enpcClass.DISCONCERTED_CONJURER] = 'processEvent040_3',
}

local amphitheatreChatter =
{
    [bahamut.enpcClass.NIALL] = 'processEvent060_2',
    [bahamut.enpcClass.YDA_SCENE] = 'processEvent060_3',
    [bahamut.enpcClass.PAPALYMO_SCENE] = 'processEvent060_4',
    [bahamut.enpcClass.FUFUCHA] = 'processEvent060_5',
    [bahamut.enpcClass.BURCHARD] = 'processEvent060_6',
    [bahamut.enpcClass.URSBAEN] = 'processEvent060_7',
    [bahamut.enpcClass.NGOLBB] = 'processEvent060_8',
    [bahamut.enpcClass.FARRIMOND] = 'processEvent060_9',
    [bahamut.enpcClass.TKEBBE] = 'processEvent060_10',
    [bahamut.enpcClass.HANDELOUP_FESTIVAL] = 'processEvent060_11',
    [bahamut.enpcClass.GRINNAUX_FESTIVAL] = 'processEvent060_12',
    [bahamut.enpcClass.SQUEALING_SPRAT] = 'processEvent060_13',
    [bahamut.enpcClass.UNDERPRIVILEGED_ORPHAN] = 'processEvent060_14',
    [bahamut.enpcClass.SUGAR_STRUNG_SCHOOLGIRL] = 'processEvent060_15',
    [bahamut.enpcClass.DESERTED_DAUGHTER] = 'processEvent060_16',
    [bahamut.enpcClass.TROUBLESOME_TOMBOY] = 'processEvent060_17',
    [bahamut.enpcClass.AGING_ELEZEN] = 'processEvent060_18',
    [bahamut.enpcClass.WISPILY_WHISKERED_WOODWORKER] = 'processEvent060_19',
    [bahamut.enpcClass.RESPECTABLE_ROEGADYN] = 'processEvent060_20',
    [bahamut.enpcClass.URBANE_ELEZEN] = 'processEvent060_21',
    [bahamut.enpcClass.MERRY_OLD_MATRON] = 'processEvent060_22',
    [bahamut.enpcClass.WELL_GROOMED_WOMAN] = 'processEvent060_23',
    [bahamut.enpcClass.GOOD_NATURED_GOODWIFE] = 'processEvent060_24',
    [bahamut.enpcClass.OVERANIMATED_HYUR] = 'processEvent060_25',
    [bahamut.enpcClass.FASTIDIOUS_FELLOW] = 'processEvent060_26',
}

local isInEcho = quest.inPrivateArea
local isOutOfEcho = quest.outOfPrivateArea

-- Retail lights the sparkle on only one of the pair at a time; both stay
-- talkable regardless, each onTalk branch reading the flag for itself.
local function isFyeUnmet(player)
    return not quest:getFlag(player, 'FyeMet')
end

local function isFyeMet(player)
    return quest:getFlag(player, 'FyeMet')
end

quest.phases =
{
    [65535] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.MIOUNNE, icon = bahamut.questIcon.MAP },
        },
    },

    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.NONOLATO, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MIOUNNE,
        },

        markers = { bahamut.journalMarker.beckonOfTheElementals.NONOLATO },
    },

    [3] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.O_APP_PESI, icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.NONOLATO,   icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MIOUNNE,
        },

        markers =
        {
            { marker = bahamut.journalMarker.beckonOfTheElementals.OAPPPESI_HOLD, when = isInEcho },
            { marker = bahamut.journalMarker.beckonOfTheElementals.NONOLATO,      when = isOutOfEcho },
        },
    },

    -- The duty owns the journal at 4 across a fail and its retry, so both
    -- routes back into it stay armed while the phase is current.
    [4] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.O_APP_PESI, icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.NONOLATO,   icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MIOUNNE,
        },

        -- Retail shows no marker inside the duty.
        markers =
        {
            { marker = bahamut.journalMarker.beckonOfTheElementals.NONOLATO, when = isOutOfEcho },
        },
    },

    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ANAIDJAA, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MIOUNNE,
        },

        markers = { bahamut.journalMarker.beckonOfTheElementals.ANAIDJAA },
    },

    -- The pearl carries this phase, so Miounne answers in person and nothing
    -- else is armed.
    [10] =
    {
        enpcs =
        {
            bahamut.enpcClass.MIOUNNE,
        },
    },

    [15] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SOILEINE, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MIOUNNE,
        },

        markers = { bahamut.journalMarker.beckonOfTheElementals.SOILEINE },
    },

    [20] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SOILEINE,          icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.DISQUIETED_LANCER,
            bahamut.enpcClass.ENTHUSIASTIC_ARCHER,
            bahamut.enpcClass.EMBITTERED_ARCHER,
            bahamut.enpcClass.SILKY_HAIRED_CONJURER,
            bahamut.enpcClass.WISE_LOOKING_CONJURER,
            bahamut.enpcClass.DISCONCERTED_CONJURER,
            bahamut.enpcClass.ENIGMATIC_CONJURER,
            bahamut.enpcClass.SOILEINE_ECHO,
            { enpc = bahamut.enpcClass.CNJ_GUILD_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.MIOUNNE,
        },

        markers =
        {
            { marker = bahamut.journalMarker.beckonOfTheElementals.CNJ_GUILD, when = isInEcho },
            { marker = bahamut.journalMarker.beckonOfTheElementals.SOILEINE,  when = isOutOfEcho },
        },
    },

    [25] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SOILEINE,   icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.SILKY_HAIRED_CONJURER,
            bahamut.enpcClass.DISCONCERTED_CONJURER,
            bahamut.enpcClass.ENIGMATIC_CONJURER,
            bahamut.enpcClass.SOILEINE_ECHO,
            { enpc = bahamut.enpcClass.FYE,        icon = bahamut.questIcon.MAP, when = isFyeUnmet },
            { enpc = bahamut.enpcClass.O_APP_PESI, icon = bahamut.questIcon.MAP, when = isFyeMet },
            bahamut.enpcClass.MIOUNNE,
        },

        markers =
        {
            {
                marker = bahamut.journalMarker.beckonOfTheElementals.FYE,
                when = function(player)
                    return isInEcho(player) and isFyeUnmet(player)
                end,
            },
            {
                marker = bahamut.journalMarker.beckonOfTheElementals.CNJ_OAPPPESI,
                when = function(player)
                    return isInEcho(player) and isFyeMet(player)
                end,
            },
            { marker = bahamut.journalMarker.beckonOfTheElementals.SOILEINE, when = isOutOfEcho },
        },
    },

    [30] =
    {
        enpcs =
        {
            bahamut.enpcClass.MIOUNNE,
        },
    },

    [35] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.AMPHITHEATRE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.MIOUNNE,
        },

        markers = { bahamut.journalMarker.beckonOfTheElementals.AMPHITHEATRE },
    },

    [40] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.FYE,                  icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.AMPHITHEATRE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.NIALL,
            bahamut.enpcClass.YDA_SCENE,
            bahamut.enpcClass.PAPALYMO_SCENE,
            bahamut.enpcClass.FUFUCHA,
            bahamut.enpcClass.BURCHARD,
            bahamut.enpcClass.URSBAEN,
            bahamut.enpcClass.NGOLBB,
            bahamut.enpcClass.FARRIMOND,
            bahamut.enpcClass.TKEBBE,
            bahamut.enpcClass.HANDELOUP_FESTIVAL,
            bahamut.enpcClass.GRINNAUX_FESTIVAL,
            bahamut.enpcClass.SQUEALING_SPRAT,
            bahamut.enpcClass.UNDERPRIVILEGED_ORPHAN,
            bahamut.enpcClass.SUGAR_STRUNG_SCHOOLGIRL,
            bahamut.enpcClass.DESERTED_DAUGHTER,
            bahamut.enpcClass.TROUBLESOME_TOMBOY,
            bahamut.enpcClass.AGING_ELEZEN,
            bahamut.enpcClass.WISPILY_WHISKERED_WOODWORKER,
            bahamut.enpcClass.RESPECTABLE_ROEGADYN,
            bahamut.enpcClass.URBANE_ELEZEN,
            bahamut.enpcClass.MERRY_OLD_MATRON,
            bahamut.enpcClass.WELL_GROOMED_WOMAN,
            bahamut.enpcClass.GOOD_NATURED_GOODWIFE,
            bahamut.enpcClass.OVERANIMATED_HYUR,
            bahamut.enpcClass.FASTIDIOUS_FELLOW,
            bahamut.enpcClass.MIOUNNE,
        },

        markers =
        {
            { marker = bahamut.journalMarker.beckonOfTheElementals.FYE_FESTIVAL, when = isInEcho },
            { marker = bahamut.journalMarker.beckonOfTheElementals.AMPHITHEATRE, when = isOutOfEcho },
        },
    },

    [45] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ECHO_CUTSCENE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.AMPHITHEATRE_TRIGGER,  icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.YDA_SCENE,
            bahamut.enpcClass.PAPALYMO_SCENE,
            bahamut.enpcClass.MIOUNNE,
        },

        markers =
        {
            -- The client draws marker 11000810 37 yalms past Yda and Papalymo, off
            -- the walk that reaches the push, so the echo sends no marker and the
            -- trigger's HIDE icon at the point beside them is the only objective mark.
            { marker = bahamut.journalMarker.beckonOfTheElementals.AMPHITHEATRE, when = isOutOfEcho },
        },
    },

    [60] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.MIOUNNE, icon = bahamut.questIcon.PLATE },
        },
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
                bahamut.displayName.MIOUNNE)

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
    local activeQuest = player:getQuest(bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS)
    if activeQuest == nil then
        return
    end

    callClientFunction(player, 'delegateEvent', player, activeQuest, 'questBaseRewardSeting')
    player:endEvent()

    -- Every park can outlive its handle, so each waiter step resolves the quest
    -- again and stops unless the ranging duty is still the live phase.
    while true do
        local fired = waitForSignalOr('wardRequest', 'spiritOfTheWoodDefeated')
        activeQuest = quest:getActiveAt(player, 4)
        if activeQuest == nil then
            return
        end

        if fired == 'wardRequest' then
            -- The duty records the actor the ward is asked from; a run without
            -- him has no menu to open, so the serial is answered unasked.
            local wardNpc = quest:getCharVar(player, 'WardNpc')
            if wardNpc == nil or wardNpc == 0 then
                quest:setCharVar(player, 'WardAnswer', quest:getCharVar(player, 'WardRequest'))
            else
                -- The ward menu's ask lives on the NPC classes, so the notice is
                -- kicked on O-App-Pesi and the delegate runs with him as the
                -- event owner, the retail talk shape.
                kickEventContinue(player, wardNpc, 'noticeEvent', 'noticeEvent')
                activeQuest = quest:getActiveAt(player, 4)
                if activeQuest == nil then
                    return
                end

                local choice = callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventTrial001')
                activeQuest = quest:getActiveAt(player, 4)
                if activeQuest == nil then
                    return
                end

                if choice == 1 or choice == 2 or choice == 3 then
                    quest:setCharVar(player, 'WardElement', choice)
                    -- Unverified client contract: the attunement ack takes no argument.
                    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventTrial002')
                    activeQuest = quest:getActiveAt(player, 4)
                    if activeQuest == nil then
                        return
                    end
                end

                -- Answering the serial the content script raised releases the
                -- pending request, so the next aspect can ask again.
                quest:setCharVar(player, 'WardAnswer', quest:getCharVar(player, 'WardRequest'))
                player:endEvent()
            end
        else
            wait(2)
            activeQuest = quest:getActiveAt(player, 4)
            if activeQuest == nil then
                return
            end

            kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
            activeQuest = quest:getActiveAt(player, 4)
            if activeQuest == nil then
                return
            end

            callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent010')
            activeQuest = quest:getActiveAt(player, 4)
            if activeQuest == nil then
                return
            end

            local result = quest:transition(player,
                {
                    milestone = 'ranging:aftermath',
                    prog = { from = 4, to = 5 },
                    journal = { phase = 5 },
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
            getWorldManager():changeZone(player, nil, 0, 15, 220.416, 10.750, -1248.641, -0.061, bahamut.zone.GRIDANIA_206)
            return
        end
    end
end

-- Prog and journal move together once, on the first duty start; a retry
-- after a fail skips this because the journal already sits at 4.
local function advanceToDuty(player, activeQuest)
    local result = quest:transition(player,
        {
            milestone = 'ranging:departure',
            prog = { from = 3, to = 4 },
            journal = { phase = 4 },
            cause = 'coroutineComplete',
        })
    if result == 'applied' then
        bahamut.quest.refreshENpcs(activeQuest)
    end

    return result
end

local function startSpiritOfTheWoodDuty(player, activeQuest)
    local contentArea = quest:createContentArea(player, 'spiritOfTheWood')
    if contentArea == nil then
        player:endEvent()
        return
    end

    local director = contentArea:getContentDirector()
    player:addDirector(director)
    director:startDirector(false)
    player:setLoginDirector(director)

    player:endEvent()

    if activeQuest:getPhase() ~= 4 then
        advanceToDuty(player, activeQuest)
    end

    -- Kick must ride the warp flush. Earlier delivery corrupts the notice record.
    player:kickEvent(director, 'noticeEvent', true)

    getWorldManager():changeZoneContent(player, contentArea, -2011.420, -11.679, -916.309, -2.815, 16)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if sequence == 20 then
        -- Class 1090178 also spawns at Camp Nine Ivies and on the mesa, so only
        -- the guild's own trigger opens the fane.
        if classId == bahamut.enpcClass.CNJ_GUILD_TRIGGER and
            player:getZoneId() == bahamut.zone.GRIDANIA_206 then
            quest:delegate(player, activeQuest, 'processEvent040')
            player:endEvent()
            quest:advanceTo(player, 25, 'fane:interior')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 11, -322.202, 8.000, -1666.206, 0.775)
            return
        end
    elseif sequence == 35 then
        if classId == bahamut.enpcClass.AMPHITHEATRE_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent060')
            player:endEvent()
            quest:advanceTo(player, 40, 'festival:arrival')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 12, -96.219, 10.356, -1632.551, 3.118)
            return
        end
    elseif sequence == 40 then
        if classId == bahamut.enpcClass.AMPHITHEATRE_TRIGGER then
            -- Same-phase replay of the festival entrance; Prog does not move.
            quest:delegate(player, activeQuest, 'processEvent060')
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 12, -96.219, 10.356, -1632.551, 3.118)
            return
        end
    elseif sequence == 45 then
        if classId == bahamut.enpcClass.ECHO_CUTSCENE_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent080')
            player:endEvent()
            quest:advanceTo(player, 60, 'echo:awakening')
            getWorldManager():changeZone(player, nil, 0, 15, 59.413, 4.000, -1219.275, 0.880, bahamut.zone.GRIDANIA)
            return
        elseif classId == bahamut.enpcClass.AMPHITHEATRE_TRIGGER then
            -- Same-phase replay of the echo scene; Prog does not move.
            quest:delegate(player, activeQuest, 'processEvent070')
            player:endEvent()
            getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 2, 15, -1939.459, 0.147, -891.202, -1.867, bahamut.zone.WEST_SHROUD)
            return
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if classId == bahamut.enpcClass.MIOUNNE and miounneReminders[sequence] ~= nil then
        quest:delegate(player, activeQuest, miounneReminders[sequence])
    elseif sequence == 0 then
        if classId == bahamut.enpcClass.NONOLATO then
            quest:delegate(player, activeQuest, 'processEvent007')
            player:endEvent()
            quest:advanceTo(player, 3, 'quiver:briefing')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 9, 228.307, 12.010, -1257.005, 0.000)
            return
        end
    elseif sequence == 3 or sequence == 4 then
        if classId == bahamut.enpcClass.NONOLATO then
            -- A player who warps out or crashes re-enters the hold echo here.
            -- The journal already sits on the ranging, so Prog does not move.
            quest:delegate(player, activeQuest, 'processEvent007_3')
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 9, 228.307, 12.010, -1257.005, 0.000)
            return
        elseif classId == bahamut.enpcClass.O_APP_PESI then
            -- The client's answer to the ranging prompt is the delegate's own
            -- result: 1 is "Yes, there is no time to lose!".
            local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent007_2')
            if answer ~= 1 then
                player:endEvent()
                return
            end

            startSpiritOfTheWoodDuty(player, activeQuest)
            return
        end
    elseif sequence == 5 then
        if classId == bahamut.enpcClass.ANAIDJAA then
            -- The pearl arms before the transition records, so the icon
            -- refresh that rides the blanket close sees both.
            quest:delegate(player, activeQuest, 'processEvent020')
            activeQuest:newNpcLsMsg(1)
            advanced = quest:advanceTo(player, 10, 'atrium:fye') == 'applied'
        end
    elseif sequence == 15 then
        if classId == bahamut.enpcClass.SOILEINE then
            quest:delegate(player, activeQuest, 'processEvent030')
            quest:setFlag(activeQuest, 'FyeMet', false)
            player:endEvent()
            quest:advanceTo(player, 20, 'fane:arrival')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 10, -239.329, 19.495, -1646.319, 3.316)
            return
        end
    elseif sequence == 20 then
        if classId == bahamut.enpcClass.SOILEINE then
            quest:delegate(player, activeQuest, 'processEvent030')
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 10, -239.329, 19.495, -1646.319, 3.316)
            return
        else
            quest:delegateChatter(player, activeQuest, classId, cnjGuildChatter)
        end
    elseif sequence == 25 then
        if classId == bahamut.enpcClass.FYE then
            if isFyeUnmet(player) then
                quest:delegate(player, activeQuest, 'processEvent045')
                quest:setFlag(activeQuest, 'FyeMet', true)
            else
                quest:delegate(player, activeQuest, 'processEvent045_2')
            end
        elseif classId == bahamut.enpcClass.O_APP_PESI then
            if isFyeUnmet(player) then
                quest:delegate(player, activeQuest, 'processEvent040_4')
            else
                quest:delegate(player, activeQuest, 'processEvent050')
                activeQuest:newNpcLsMsg(1)
                player:endEvent()
                quest:advanceTo(player, 30, 'fane:farewell')
                getWorldManager():warpToPublicArea(player)
                return
            end
        elseif classId == bahamut.enpcClass.SOILEINE then
            -- This talk returns to SEQ_020. Replay the fane interior without
            -- moving Prog backward.
            quest:delegate(player, activeQuest, 'processEvent030')
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 11, -322.202, 8.000, -1666.206, 0.775)
            return
        else
            quest:delegateChatter(player, activeQuest, classId, fyeRoomChatter)
        end
    elseif sequence == 40 then
        if classId == bahamut.enpcClass.FYE then
            quest:delegate(player, activeQuest, 'processEvent070')
            player:endEvent()
            quest:advanceTo(player, 45, 'festival:echo')
            getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 2, 15, -1939.459, 0.147, -891.202, -1.867, bahamut.zone.WEST_SHROUD)
            return
        else
            quest:delegateChatter(player, activeQuest, classId, amphitheatreChatter)
        end
    elseif sequence == 45 then
        -- Both stand inside the push circle (spawn 1411, radius 6), so the walk
        -- fires the cutscene before either talk is in reach; the lines stay as
        -- the fallback for a push that does not fire.
        if classId == bahamut.enpcClass.YDA_SCENE then
            quest:delegate(player, activeQuest, 'processEvent070_2')
        elseif classId == bahamut.enpcClass.PAPALYMO_SCENE then
            quest:delegate(player, activeQuest, 'processEvent070_3')
        end
    end

    -- The declared section owns Miounne at 60 and the offer owns her before
    -- the quest is held, so neither phase reaches this hook.

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

local completeForMiounne = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 61 },
        journal = { phase = 61 },
    })

local function miounneTurnInOnFinish(player, npc, activeQuest)
    -- Apply the transition only after the reward dialog resumes.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if completeForMiounne(player, npc, activeQuest) == 'applied' then
        player:completeQuest(bahamut.quest.mainScenario.BECKON_OF_THE_ELEMENTALS)
    end
end

local acceptFromMiounne = quest:chainOffer('processEventMiounneStart', 'Man2g0')

quest.offers =
{
    {
        -- Whispers in the Wood offers itself at OFFER in this bucket too; the
        -- two offers are mutually exclusive by prerequisite (this leg needs
        -- Whispers completed), and the side quests here sit at DEFAULT, so
        -- OFFER keeps this offer out of their tier.
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromMiounne,
            },
        },
    },
}

quest.sections =
{
    -- Miounne pays out the tale at the Carline Canopy. ACTIVE keeps the
    -- turn-in above the side-quest sections that share this Miounne bucket
    -- at DEFAULT; a same-tier simultaneous match there is a dispatch error.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 60
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = function(player, npc, activeQuest, eventName)
                    -- Client contract: the current max level; texts 279 and 280 branch on 18
                    -- (RYb4Ege4POs 10:14 reads 279 for a rank-20 character).
                    return quest:progressEvent('processEvent080_01', quest.highestClassLevel(player))
                end,
            },

            onFinish =
            {
                ['processEvent080_01'] = miounneTurnInOnFinish,
            },
        },
    },
}

return quest
