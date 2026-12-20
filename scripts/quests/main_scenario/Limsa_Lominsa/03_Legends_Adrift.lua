-----------------------------------
-- Quest: Legends Adrift
-- Quest ID: 110003
-- Quest Actor: Man1l0
-- Wiki: https://bahamut.miraheze.org/wiki/Legends_Adrift
-- Seq 65535: offered by Baderon
-- Seq 0: the Wench echo conversations
-- Seq 10: Baderon's briefing
-- Seq 20: Waekbyrt's briefing
-- Seq 30: the Astalicia lower-deck echo
-- Seq 40: the Astalicia upper-deck echo
-- Seq 50: Baderon's linkpearl dispatch to the Fishermen's Guild
-- Seq 60: the Fishermen's Guild visit
-- Seq 70: the sea-field visit
-- Seq 80: Baderon's sea-field linkpearl report
-- Seq 90: P'tahjha's briefing
-- Seq 100: the Arcanists' Guild gate echo below
-- Seq 110: the Arcanists' Guild gate echo above
-- Seq 120: Baderon's closing linkpearl and P'tahjha follow-up
-- Seq 122: Baderon's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.LEGENDS_ADRIFT)

quest.rewards =
{
    ['completion:event'] = { exp = 300, gil = 15000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 122
end

-- Baderon's linkpearl packs, in the order the story reads them.
local npcLsMsgs =
{
    { 57,  58, 59 }, -- SEQ_050: sending the adventurer to the Fishermen's guild
    { 92,  93, 94 }, -- SEQ_070: the sea-field report
    { 140, 141 },    -- SEQ_120: the closing call before the reward
}

-- A pearl call is readable at the phase that armed it and at the phase its read
-- advances to, so both phases select the same pack.
local npcLsPackByPhase =
{
    [50] = 1,
    [60] = 1,
    [80] = 2,
    [90] = 2,
    [120] = 3,
    [122] = 3,
}

-- Reading the pearl is what advances these three phases.
local npcLsAdvance =
{
    [50] = { to = 60, milestone = 'linkshell:060' },
    [80] = { to = 90, milestone = 'linkshell:090' },
    [120] = { to = 122, milestone = 'linkshell:122' },
}

-- The Echo crowds answer one line each, so the class-to-event map is the action.
local wenchEchoChatter =
{
    [bahamut.enpcClass.ADVENTURER] = 'processEvent200_2',
    [bahamut.enpcClass.WHISPERING_ADVENTURER] = 'processEvent200_3',
    [bahamut.enpcClass.UNAPPROACHABLE_ADVENTURER] = 'processEvent200_4',
    [bahamut.enpcClass.FISH_SMELLING_ADVENTURER] = 'processEvent200_5',
    [bahamut.enpcClass.SPEAR_WIELDING_ADVENTURER] = 'processEvent200_6',
    [bahamut.enpcClass.BADERON] = 'processEvent200_7',
}

local astaliciaChatter =
{
    [bahamut.enpcClass.HULKING_CUDA_KNIGHT] = 'processEvent400_2',
    [bahamut.enpcClass.SOPHISTICATED_CUDA_KNIGHT] = 'processEvent400_3',
    [bahamut.enpcClass.FRIGHTENED_CUDA_KNIGHT] = 'processEvent400_4',
    [bahamut.enpcClass.ZEALOUS_PIRATE] = 'processEvent400_5',
    [bahamut.enpcClass.ENRAGED_PIRATE] = 'processEvent400_6',
    [bahamut.enpcClass.WAEKBYRT] = 'processEvent400_7',
    [bahamut.enpcClass.PINE_SCENTED_PIRATE] = 'processEvent410_2',
    [bahamut.enpcClass.BARITONE_PIRATE] = 'processEvent410_3',
    [bahamut.enpcClass.BAYARD] = 'processEvent410_4',
    [bahamut.enpcClass.DISGRUNTLED_PIRATE] = 'processEvent410_5',
}

local gateEchoChatter =
{
    [bahamut.enpcClass.ASSESSOR1] = 'processEvent2000_2',
    [bahamut.enpcClass.ASSESSOR2] = 'processEvent2000_3',
    [bahamut.enpcClass.HALDBERK] = 'processEvent2000_4',
    [bahamut.enpcClass.LILINA] = 'processEvent2000_5',
    [bahamut.enpcClass.VOLUPTUOUS_PIRATE] = 'processEvent2000_6',
    [bahamut.enpcClass.PEACOCKISH_PIRATE] = 'processEvent2000_7',
    [bahamut.enpcClass.MERODAULYN] = 'processEvent2000_8',
    [bahamut.enpcClass.COQUETTISH_PIRATE] = 'processEvent2000_9',
    [bahamut.enpcClass.THEWY_PIRATE] = 'processEvent2000_10',
    [bahamut.enpcClass.FRECKLED_PIRATE] = 'processEvent2000_11',
    [bahamut.enpcClass.IVAN] = 'processEvent2000_12',
}

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            bahamut.enpcClass.BADERON,
            bahamut.enpcClass.ADVENTURER,
            bahamut.enpcClass.WHISPERING_ADVENTURER,
            bahamut.enpcClass.UNAPPROACHABLE_ADVENTURER,
            bahamut.enpcClass.FISH_SMELLING_ADVENTURER,
            bahamut.enpcClass.SPEAR_WIELDING_ADVENTURER,
            { enpc = bahamut.enpcClass.TRIGGER_ADVGUILD, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.legendsAdrift.TRIGGER_ADVGUILD },
    },

    [10] =
    {
        enpcs =
        {
            bahamut.enpcClass.ADVENTURER,
            bahamut.enpcClass.WHISPERING_ADVENTURER,
            bahamut.enpcClass.UNAPPROACHABLE_ADVENTURER,
            bahamut.enpcClass.FISH_SMELLING_ADVENTURER,
            bahamut.enpcClass.SPEAR_WIELDING_ADVENTURER,
            bahamut.enpcClass.YSHTOLA,
            { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.legendsAdrift.BADERON },
    },

    [20] =
    {
        enpcs =
        {
            bahamut.enpcClass.BADERON,
            { enpc = bahamut.enpcClass.WAEKBYRT, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.legendsAdrift.WAEKBYRT },
    },

    [30] =
    {
        enpcs =
        {
            bahamut.enpcClass.HULKING_CUDA_KNIGHT,
            bahamut.enpcClass.SOPHISTICATED_CUDA_KNIGHT,
            bahamut.enpcClass.FRIGHTENED_CUDA_KNIGHT,
            bahamut.enpcClass.ZEALOUS_PIRATE,
            bahamut.enpcClass.ENRAGED_PIRATE,
            bahamut.enpcClass.WAEKBYRT,
            { enpc = bahamut.enpcClass.TRIGGER_MRD, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.legendsAdrift.TRIGGER_MRD_LOWER },
    },

    [40] =
    {
        enpcs =
        {
            bahamut.enpcClass.PINE_SCENTED_PIRATE,
            bahamut.enpcClass.BARITONE_PIRATE,
            bahamut.enpcClass.BAYARD,
            bahamut.enpcClass.DISGRUNTLED_PIRATE,
            { enpc = bahamut.enpcClass.TRIGGER_MRD, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.legendsAdrift.TRIGGER_MRD_UPPER },
    },

    [60] =
    {
        enpcs =
        {
            bahamut.enpcClass.BADERON,
            { enpc = bahamut.enpcClass.TRIGGER_FSH, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.legendsAdrift.TRIGGER_FSH },
    },

    [70] =
    {
        enpcs =
        {
            bahamut.enpcClass.NNMULIKA,
            { enpc = bahamut.enpcClass.TRIGGER_SEAFLD, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.legendsAdrift.TRIGGER_SEAFLD },
    },

    [80] =
    {
        enpcs =
        {
            bahamut.enpcClass.NNMULIKA,
        },
    },

    [90] =
    {
        enpcs =
        {
            bahamut.enpcClass.BADERON,
            bahamut.enpcClass.NNMULIKA,
            { enpc = bahamut.enpcClass.PTAHJHA, icon = bahamut.questIcon.MAP },
        },

        markers = { bahamut.journalMarker.legendsAdrift.PTAHJHA },
    },

    [100] =
    {
        enpcs =
        {
            bahamut.enpcClass.ASSESSOR1,
            bahamut.enpcClass.ASSESSOR2,
            bahamut.enpcClass.HALDBERK,
            bahamut.enpcClass.LILINA,
            bahamut.enpcClass.VOLUPTUOUS_PIRATE,
            bahamut.enpcClass.PEACOCKISH_PIRATE,
            bahamut.enpcClass.MERODAULYN,
            bahamut.enpcClass.COQUETTISH_PIRATE,
            bahamut.enpcClass.THEWY_PIRATE,
            bahamut.enpcClass.FRECKLED_PIRATE,
            bahamut.enpcClass.IVAN,
            { enpc = bahamut.enpcClass.TRIGGER_ACN_LOWER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.legendsAdrift.TRIGGER_ACN_LOWER },
    },

    [110] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TRIGGER_ACN_UPPER, icon = bahamut.questIcon.HIDE, talk = false, push = true },
        },

        markers = { bahamut.journalMarker.legendsAdrift.TRIGGER_ACN_UPPER },
    },

    [120] =
    {
        enpcs =
        {
            bahamut.enpcClass.BADERON,
            bahamut.enpcClass.PTAHJHA,
        },
    },

    [122] =
    {
        enpcs =
        {
            bahamut.enpcClass.PTAHJHA,
            { enpc = bahamut.enpcClass.BADERON, icon = bahamut.questIcon.PLATE },
        },

        markers = { bahamut.journalMarker.legendsAdrift.BADERON },
    },
}

-- The linkshell sender is a display id rather than an ENpc actor class.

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

    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 3, -430.550, 40.200, 185.410, 1.890)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()
    local advanced = false

    if sequence == 0 then
        if classId == bahamut.enpcClass.TRIGGER_ADVGUILD then
            quest:delegate(player, activeQuest, 'processEvent210')
            advanced = quest:advanceTo(player, 10, 'adventurers:guild') == 'applied'
        end
    elseif sequence == 30 then
        if classId == bahamut.enpcClass.TRIGGER_MRD then
            quest:delegate(player, activeQuest, 'processEvent410')
            player:endEvent()
            quest:advanceTo(player, 40, 'marauders:lower')
            getWorldManager():warpToPosition(player, -764.519, -3.146, 384.154, 1.575)
            return
        end
    elseif sequence == 40 then
        if classId == bahamut.enpcClass.TRIGGER_MRD then
            quest:delegate(player, activeQuest, 'processEvent420')
            activeQuest:newNpcLsMsg(1)
            player:endEvent()
            quest:advanceTo(player, 50, 'marauders:upper')
            getWorldManager():warpToPublicArea(player)
            return
        end
    elseif sequence == 60 then
        if classId == bahamut.enpcClass.TRIGGER_FSH then
            quest:delegate(player, activeQuest, 'processEvent600')
            advanced = quest:advanceTo(player, 70, 'fishermen:trigger') == 'applied'
        end
    elseif sequence == 70 then
        if classId == bahamut.enpcClass.TRIGGER_SEAFLD then
            quest:delegate(player, activeQuest, 'processEvent610')
            activeQuest:newNpcLsMsg(1)
            advanced = quest:advanceTo(player, 80, 'seafield:sthalmann') == 'applied'
        end
    elseif sequence == 100 then
        if classId == bahamut.enpcClass.TRIGGER_ACN_LOWER then
            quest:delegate(player, activeQuest, 'processEvent2001')
            player:endEvent()
            quest:advanceTo(player, 110, 'arcanists:lower')
            getWorldManager():warpToPosition(player, -785.938, -0.620, 189.044, 3.090)
            return
        end
    elseif sequence == 110 then
        if classId == bahamut.enpcClass.TRIGGER_ACN_UPPER then
            quest:delegate(player, activeQuest, 'processEvent2002')
            activeQuest:newNpcLsMsg(1)
            player:endEvent()
            quest:advanceTo(player, 120, 'arcanists:upper')
            getWorldManager():warpToPublicArea(player)
            return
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

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if sequence == 0 then
        quest:delegateChatter(player, activeQuest, classId, wenchEchoChatter)
    elseif sequence == 10 then
        if classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent215')
            player:endEvent()
            quest:advanceTo(player, 20, 'baderon:briefing')
            getWorldManager():warpToPublicArea(player)
            return
        elseif classId == bahamut.enpcClass.YSHTOLA then
            quest:delegate(player, activeQuest, 'processEvent200_8')
        else
            quest:delegateChatter(player, activeQuest, classId, wenchEchoChatter)
        end
    elseif sequence == 20 then
        if classId == bahamut.enpcClass.WAEKBYRT then
            quest:delegate(player, activeQuest, 'processEvent400')
            player:endEvent()
            quest:advanceTo(player, 30, 'waekbyrt:briefing')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 6, -754.030, 7.352, 382.872, 3.133)
            return
        elseif classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent215_2')
        end
    elseif sequence == 30 or sequence == 40 then
        quest:delegateChatter(player, activeQuest, classId, astaliciaChatter)
    elseif sequence == 60 then
        if classId == bahamut.enpcClass.NNMULIKA then
            quest:delegate(player, activeQuest, 'processEvent600')
        elseif classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent420_2')
        end
    elseif sequence == 70 then
        if classId == bahamut.enpcClass.NNMULIKA then
            quest:delegate(player, activeQuest, 'processEvent600_2')
        end
    elseif sequence == 80 then
        if classId == bahamut.enpcClass.NNMULIKA then
            quest:delegate(player, activeQuest, 'processEvent1000_2')
        end
    elseif sequence == 90 then
        if classId == bahamut.enpcClass.PTAHJHA then
            quest:delegate(player, activeQuest, 'processEvent2000')
            player:endEvent()
            quest:advanceTo(player, 100, 'ptahjha:briefing')
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 7)
            return
        elseif classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent610_2')
        elseif classId == bahamut.enpcClass.NNMULIKA then
            quest:delegate(player, activeQuest, 'processEvent1000_3')
        end
    elseif sequence == 100 then
        quest:delegateChatter(player, activeQuest, classId, gateEchoChatter)
    elseif sequence == 120 then
        if classId == bahamut.enpcClass.BADERON then
            quest:delegate(player, activeQuest, 'processEvent2002_2')
        elseif classId == bahamut.enpcClass.PTAHJHA then
            quest:delegate(player, activeQuest, 'processEvent1000_4')
        end

        -- The declared section below owns Baderon at 122, so this
        -- engine-hook fallback never sees him; phases[122] still lists him
        -- for the icon only.
    elseif sequence == 122 then
        if classId == bahamut.enpcClass.PTAHJHA then
            quest:delegate(player, activeQuest, 'processEvent1000_4')
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

local completeForBaderon = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 123 },
        journal = { phase = 123 },
    })

local function baderonTurnInOnFinish(player, npc, activeQuest)
    -- Apply the transition only after the reward dialog resumes.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    if completeForBaderon(player, npc, activeQuest) == 'applied' then
        player:completeQuest(bahamut.quest.mainScenario.LEGENDS_ADRIFT)
    end
end

local acceptFromBaderon = quest:chainOffer('processEvent200', 'Man1l0')

-- The offer marker comes from onSpawnGraphic below, not a phase declaration.
quest.offers =
{
    {
        -- Baderon also offers Never the Twain Shall Meet once this leg closes.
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
    -- Baderon pays out the tale at the Drowning Wench; the next leg's
    -- routes on the same actor sit a tier below this section's default.
    {
        check = function(player, prog)
            return prog == 122
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Baderon'] = quest:progressEvent('processEventComplete'),

            onFinish =
            {
                ['processEventComplete'] = baderonTurnInOnFinish,
            },
        },
    },
}

return quest
