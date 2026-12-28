-----------------------------------
-- Quest: Whispers in the Wood
-- Quest ID: 110007
-- Quest Actor: Man1g0
-- Wiki: https://bahamut.miraheze.org/wiki/Whispers_in_the_Wood
-- Seq 65535: offered by Miounne
-- Seq 0: Anaidjaa's briefing and the Oak Atrium entry
-- Seq 5: the Oak Atrium echo conversations
-- Seq 10: the Acorn Orchard echo and Fye
-- Seq 15: departure from the Acorn Orchard echo
-- Seq 20: Miounne's linkpearl about Brother E-Sumi
-- Seq 25: the Growery errand
-- Seq 30: approach the Lifemend Stump and begin the moogle parley
-- Seq 35: the Lifemend Stump echo
-- Seq 40: report to Opyltyl
-- Seq 45: Miounne's linkpearl about the Gods' Quiver
-- Seq 50: Nonolato at the Quiver's Hold
-- Seq 55: the Quiver's Hold Arc Door
-- Seq 60: Miounne's closing linkpearl
-- Seq 65: Miounne's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.WHISPERS_IN_THE_WOOD)

quest.rewards =
{
    -- 15000 gil + 300 exp per xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/
    -- quest-walkthroughs.csv row 110007, whose reward_patch_notes column records the experience
    -- as added in patch 1.18.
    ['completion:event'] = { exp = 300, gil = 15000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 65
end

local npcLsMsgs =
{
    { 96,  97,  98 },  -- SEQ_020: Brother E-Sumi has returned for the rites
    { 170, 171, 172 }, -- SEQ_045: the Gods' Quiver asks after the adventurer
    { 231, 232 },      -- SEQ_060: the closing call before the reward
}

-- A pearl call is readable at the phase that armed it and at the phase its read
-- advances to, so both phases select the same pack.
local npcLsPackByPhase =
{
    [20] = 1,
    [25] = 1,
    [45] = 2,
    [50] = 2,
    [60] = 3,
    [65] = 3,
}

-- Reading the pearl is what advances these three phases.
local npcLsAdvance =
{
    [20] = { to = 25, milestone = 'linkshell:025' },
    [45] = { to = 50, milestone = 'linkshell:050' },
    [60] = { to = 65, milestone = 'linkshell:065' },
}

-- Miounne restates the standing objective in person; each line is the spoken
-- twin of the pearl call that covers the same stretch of the story.
local miounneReminders =
{
    [0] = 'processEvent000_2',
    [5] = 'processEvent000_2',
    [10] = 'processEvent000_2',
    [15] = 'processEvent000_2',
    [20] = 'processEvent040_2',
    [25] = 'processEvent040_2',
    [30] = 'processEvent050_2',
    [35] = 'processEvent050_2',
    [45] = 'processEvent080_3',
    [50] = 'processEvent080_3',
}

local oakAtriumChatter =
{
    [bahamut.enpcClass.ZEZEKUTA] = 'processEvent010_2',
    [bahamut.enpcClass.FRANCES] = 'processEvent010_4',
    [bahamut.enpcClass.CAPLAN] = 'processEvent010_5',
    [bahamut.enpcClass.ULMHYLT] = 'processEvent010_6',
    [bahamut.enpcClass.DECIMA] = 'processEvent010_7',
    [bahamut.enpcClass.CHALYO_TAMLYO] = 'processEvent010_8',
}

local acornOrchardChatter =
{
    [bahamut.enpcClass.DESERTED_DAUGHTER] = 'processEvent020_3',
    [bahamut.enpcClass.TROUBLESOME_TOMBOY] = 'processEvent020_4',
}

local isInEcho = quest.inPrivateArea
local isOutOfEcho = quest.outOfPrivateArea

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
            { enpc = bahamut.enpcClass.ANAIDJAA, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MIOUNNE,
        },

        markers = { bahamut.journalMarker.whispersInTheWood.ANAIDJAA },
    },

    [5] =
    {
        enpcs =
        {
            bahamut.enpcClass.FRANCES,
            bahamut.enpcClass.ANAIDJAA,
            bahamut.enpcClass.ZEZEKUTA,
            bahamut.enpcClass.CAPLAN,
            bahamut.enpcClass.CHALYO_TAMLYO,
            bahamut.enpcClass.DECIMA,
            bahamut.enpcClass.ULMHYLT,
            bahamut.enpcClass.MIOUNNE,
            { enpc = bahamut.enpcClass.CRP_ECHO_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        -- Outside the echo the journal points back at Anaidjaa's counter.
        markers =
        {
            { marker = bahamut.journalMarker.whispersInTheWood.CRP_DOOR, when = isInEcho },
            { marker = bahamut.journalMarker.whispersInTheWood.ANAIDJAA, when = isOutOfEcho },
        },
    },

    [10] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.FYE,      icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.DESERTED_DAUGHTER,
            bahamut.enpcClass.TROUBLESOME_TOMBOY,
            bahamut.enpcClass.MIOUNNE,
            -- Anaidjaa spawns only in the public Atrium and the level-6 echo,
            -- so this row reaches the escaped adventurer's recovery route.
            { enpc = bahamut.enpcClass.ANAIDJAA, icon = bahamut.questIcon.MAP },
        },

        markers =
        {
            { marker = bahamut.journalMarker.whispersInTheWood.FYE,      when = isInEcho },
            { marker = bahamut.journalMarker.whispersInTheWood.ANAIDJAA, when = isOutOfEcho },
        },
    },

    [15] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ORCHARD_EXIT_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.DESERTED_DAUGHTER,
            bahamut.enpcClass.TROUBLESOME_TOMBOY,
            bahamut.enpcClass.MIOUNNE,
            { enpc = bahamut.enpcClass.ANAIDJAA,             icon = bahamut.questIcon.MAP },
        },

        markers =
        {
            { marker = bahamut.journalMarker.whispersInTheWood.ORCHARD_EXIT, when = isInEcho },
            { marker = bahamut.journalMarker.whispersInTheWood.ANAIDJAA,     when = isOutOfEcho },
        },
    },

    -- The pearl carries this phase, so Miounne answers in person and nothing
    -- else is armed.
    [20] =
    {
        enpcs =
        {
            bahamut.enpcClass.MIOUNNE,
        },
    },

    [25] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.BTN_DOOR_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.MIOUNNE,
        },

        markers = { bahamut.journalMarker.whispersInTheWood.BTN_DOOR },
    },

    [30] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.STUMP_APPROACH_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.MIOUNNE,
        },

        markers = { bahamut.journalMarker.whispersInTheWood.STUMP },
    },

    [35] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.STUMP_APPROACH_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            { enpc = bahamut.enpcClass.STUMP_ECHO_TRIGGER,     icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.MIOUNNE,
        },

        markers =
        {
            { marker = bahamut.journalMarker.whispersInTheWood.STUMP_ECHO, when = isInEcho },
            { marker = bahamut.journalMarker.whispersInTheWood.STUMP,      when = isOutOfEcho },
        },
    },

    [40] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OPYLTYL, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.whispersInTheWood.OPYLTYL },
    },

    [45] =
    {
        enpcs =
        {
            bahamut.enpcClass.MIOUNNE,
        },
    },

    [50] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.NONOLATO, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.MIOUNNE,
        },

        markers = { bahamut.journalMarker.whispersInTheWood.NONOLATO },
    },

    [55] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ARC_DOOR_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
            bahamut.enpcClass.NONOLATO,
        },

        markers = { bahamut.journalMarker.whispersInTheWood.ARC_DOOR },
    },

    [65] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.MIOUNNE, icon = bahamut.questIcon.PLATE },
        },

        markers = { bahamut.journalMarker.whispersInTheWood.MIOUNNE },
    },
}

-- An adventurer who leaves an echo re-enters through Anaidjaa. The journal
-- does not move, so the replay plays the scene that leads into the level the
-- current phase owns: level 6 the Oak Atrium, 7 and 8 the Acorn Orchard.
local function replayEchoEntry(player, activeQuest, eventName, level)
    quest:delegate(player, activeQuest, eventName)
    player:endEvent()
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', level)
end

quest.onStart = quest:startHook()

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if sequence == 5 then
        if classId == bahamut.enpcClass.CRP_ECHO_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent020')
            player:endEvent()
            quest:advanceTo(player, 10, 'acorn-orchard:echo')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 7)
            return
        end
    elseif sequence == 15 then
        if classId == bahamut.enpcClass.ORCHARD_EXIT_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent040')
            activeQuest:newNpcLsMsg(1)
            player:endEvent()
            quest:advanceTo(player, 20, 'mask:report')
            getWorldManager():warpToPublicArea(player)
            return
        end
    elseif sequence == 25 then
        if classId == bahamut.enpcClass.BTN_DOOR_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent050')
            advanced = quest:advanceTo(player, 30, 'growery:errand') == 'applied'
        end

        -- The stump is beyond the Central Shroud seam. Its echo shares the
        -- field zone because warpToPrivateArea keeps the current zone.
    elseif sequence == 30 then
        if classId == bahamut.enpcClass.STUMP_APPROACH_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent060')
            player:endEvent()
            quest:advanceTo(player, 35, 'moogle:parley')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 13, -650.565, 21.530, -1109.064, 0.398)
            return
        end
    elseif sequence == 35 then
        if classId == bahamut.enpcClass.STUMP_ECHO_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent070')
            player:endEvent()
            quest:advanceTo(player, 40, 'moogle:farewell')
            getWorldManager():warpToPublicArea(player)
            return
        elseif classId == bahamut.enpcClass.STUMP_APPROACH_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent060')
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 13, -650.565, 21.530, -1109.064, 0.398)
            return
        end
    elseif sequence == 55 then
        if classId == bahamut.enpcClass.ARC_DOOR_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent100')
            activeQuest:newNpcLsMsg(1)
            advanced = quest:advanceTo(player, 60, 'quiver:hall') == 'applied'
        end
    end

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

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

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if classId == bahamut.enpcClass.MIOUNNE and miounneReminders[sequence] ~= nil then
        quest:delegate(player, activeQuest, miounneReminders[sequence])
    elseif sequence == 0 then
        if classId == bahamut.enpcClass.ANAIDJAA then
            quest:delegate(player, activeQuest, 'processEvent010')
            player:endEvent()
            quest:advanceTo(player, 5, 'oak-atrium:echo')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 6)
            return
        end
    elseif sequence == 5 then
        if classId == bahamut.enpcClass.ANAIDJAA then
            if isInEcho(player) then
                quest:delegate(player, activeQuest, 'processEvent010_3')
            else
                replayEchoEntry(player, activeQuest, 'processEvent010', 6)
                return
            end
        else
            quest:delegateChatter(player, activeQuest, classId, oakAtriumChatter)
        end
    elseif sequence == 10 then
        if classId == bahamut.enpcClass.FYE then
            quest:delegate(player, activeQuest, 'processEvent030')
            player:endEvent()
            quest:advanceTo(player, 15, 'orchard:farewell')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 8)
            return
        elseif classId == bahamut.enpcClass.ANAIDJAA then
            replayEchoEntry(player, activeQuest, 'processEvent020', 7)
            return
        else
            quest:delegateChatter(player, activeQuest, classId, acornOrchardChatter)
        end
    elseif sequence == 15 then
        if classId == bahamut.enpcClass.ANAIDJAA then
            replayEchoEntry(player, activeQuest, 'processEvent030', 8)
            return
        else
            quest:delegateChatter(player, activeQuest, classId, acornOrchardChatter)
        end
    elseif sequence == 40 then
        if classId == bahamut.enpcClass.OPYLTYL then
            quest:delegate(player, activeQuest, 'processEvent080')
            activeQuest:newNpcLsMsg(1)
            advanced = quest:advanceTo(player, 45, 'growery:report') == 'applied'
        end
    elseif sequence == 50 then
        if classId == bahamut.enpcClass.NONOLATO then
            quest:delegate(player, activeQuest, 'processEvent090')
            advanced = quest:advanceTo(player, 55, 'quiver:briefing') == 'applied'
        end
    elseif sequence == 55 then
        if classId == bahamut.enpcClass.NONOLATO then
            quest:delegate(player, activeQuest, 'processEvent090_2')
        end
    end

    -- The declared section owns Miounne at 65 and the offer owns her before
    -- the quest is held, so neither phase reaches this hook.

    player:endEvent()
    if not advanced then
        activeQuest:updateENpcs()
    end
end

local completeForMiounne = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 70 },
        journal = { phase = 70 },
    })

local function miounneTurnInOnFinish(player, npc, activeQuest)
    -- Apply the transition only after the reward dialog resumes.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if completeForMiounne(player, npc, activeQuest) == 'applied' then
        player:completeQuest(bahamut.quest.mainScenario.WHISPERS_IN_THE_WOOD)
    end
end

local acceptFromMiounne = quest:chainOffer('processEventMiounneStart', 'Man1g0')

quest.offers =
{
    {
        -- Miounne also offers Beckon of the Elementals once this leg closes.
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
            return prog == 65
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventComplete'),
            },

            onFinish =
            {
                ['processEventComplete'] = miounneTurnInOnFinish,
            },
        },
    },
}

return quest
