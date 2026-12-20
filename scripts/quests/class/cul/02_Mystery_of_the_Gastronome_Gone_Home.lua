-----------------------------------
-- Quest: Mystery of the Gastronome Gone Home
-- Quest ID: 110441
-- Quest Actor: Cul300
-- Wiki: https://bahamut.miraheze.org/wiki/Mystery_of_the_Gastronome_Gone_Home
-- Seq 0: Charlys's briefing in Limsa Lominsa
-- Seq 5: Prudentia's account at the Bismarck
-- Seq 10: Charlys's lead, Deaustie, and the thickset tailor in Ul'dah
-- Seq 15: the Parley with the thickset tailor
-- Seq 25: the report to Charlys
-- Seq 30: the alley objective in Limsa Lominsa
-- Seq 35: Charlys's reward
-----------------------------------

local quest = Quest:new(bahamut.quest.class.culinarian.MYSTERY_OF_THE_GASTRONOME_GONE_HOME)

quest.flags =
{
    Led = 0,
    Questioned = 1,
    ParleyWon = 2,
    ParleyTutorialSeen = 3,
    ParleyWinSeen = 4,
}

quest.rewards =
{
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.culinarian.SHOWDOWN)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 35
end

-- 51050 "Target [$E8(2)] and select Parley from the interaction menu."
local parleyTargetMessageId = 51050

local isLeadPending = quest:flagCheck(nil, 'Led')
local isQuestionPending = quest:flagCheck('Led', 'Questioned')
local isTailorWaiting = quest:flagCheck('Questioned')

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.CHARLYS, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.CHARLYS },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.PRUDENTIA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.PRUDENTIA },
    },

    [10] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.CHARLYS,         icon = bahamut.questIcon.MAP, when = isLeadPending },
            { enpc = bahamut.enpcClass.DEAUSTIE,        icon = bahamut.questIcon.MAP, when = isQuestionPending },
            { enpc = bahamut.enpcClass.THICKSET_TAILOR, icon = bahamut.questIcon.MAP, when = isTailorWaiting },
        },

        markers =
        {
            { marker = bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.CHARLYS,         when = isLeadPending },
            { marker = bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.DEAUSTIE,        when = isQuestionPending },
            { marker = bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.THICKSET_TAILOR, when = isTailorWaiting },
        },
    },

    [15] =
    {
        enpcs = { { enpc = bahamut.enpcClass.THICKSET_TAILOR, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.THICKSET_TAILOR },
    },

    [25] =
    {
        enpcs = { { enpc = bahamut.enpcClass.CHARLYS, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.CHARLYS2 },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Cul300_Alley_Trigger' } },
        markers = { bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.OBJECTIVE },
    },

    [35] =
    {
        enpcs = { { enpc = bahamut.enpcClass.CHARLYS, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.mysteryOfTheGastronomeGoneHome.CHARLYS3 },
    },
}

-- The journal counts the lead and the question, and the tailor's talk closes the step.
quest.getJournalInformation = function(player, activeQuest)
    if quest:getProg(player) ~= 10 then
        return 0, 0, 0, 0, 0
    end

    local done = (quest:getFlag(activeQuest, 'Led') and 1 or 0) + (quest:getFlag(activeQuest, 'Questioned') and 1 or 0)
    return done, 0, 0, 0, 3
end

-- Row 3001 of xtx/negotiationTable is this quest's board. The topics are chosen
-- by the server, since no ledger shows it.
bahamut.parley.register('Cul300_Thickset_Tailor',
    {
        negotiationRow = 3001,
        displayNameId = bahamut.displayName.THICKSET_TAILOR,
        topics =
        {
            bahamut.parley.topic.CULINARIANS,
            bahamut.parley.topic.WEAVERS,
            bahamut.parley.topic.LEATHERWORKERS,
            bahamut.parley.topic.GOLDSMITHS,
            bahamut.parley.topic.ALCHEMISTS,
            bahamut.parley.topic.ULDAHN_HISTORY,
            bahamut.parley.topic.FIRE_CRYSTAL,
            bahamut.parley.topic.EARTH_CRYSTAL,
            bahamut.parley.topic.GIL,
        },
        canParley = function(player)
            return player:hasQuest(bahamut.quest.class.culinarian.MYSTERY_OF_THE_GASTRONOME_GONE_HOME) and
                quest:getProg(player) == 15 and
                not quest:getFlag(player, 'ParleyWon')
        end,
        shouldShowTutorial = function(player)
            return quest:setFlag(player, 'ParleyTutorialSeen', true)
        end,
        shouldShowWinTutorial = function(player)
            return quest:setFlag(player, 'ParleyWinSeen', true)
        end,
        onGameStarted = function(player)
        end,
        onGameEnded = function(player, outcome)
            if outcome == 'won' then
                quest:setFlag(player, 'ParleyWon', true)
            end
        end,
    })

-- The lead and the question have no recovered scene, so each only records its flag.
local function newFlagOnTrigger(flag)
    return function(player, npc, activeQuest)
        quest:setFlag(activeQuest, flag, true)
        quest:updateENpcs(player)
        player:endEvent()
    end
end

-- The setup scene points at the Parley menu until the board is won.
local function tailorOnTrigger(player, npc, activeQuest)
    if quest:getFlag(activeQuest, 'ParleyWon') then
        return quest:progressEvent('processEvent020')
    end

    player:sendGameMessage(getWorldMaster(), parleyTargetMessageId, bahamut.messageType.SYSTEM,
        0, bahamut.displayName.THICKSET_TAILOR)
    return quest:progressEvent('processEvent016')
end

local completeForCharlys = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 35 },
        journal = { phase = 35 },
        complete = true,
    })

-- The reward answers only while the player is again a Culinarian of the offer
-- level; a class change pauses the quest instead of paying the new active class.
local function charlysRewardOnFinish(player, npc, activeQuest)
    if not quest:meetsLevelRequirement(player) then
        return
    end

    local progFrom = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not quest:meetsLevelRequirement(player) then
        return
    end

    completeForCharlys(player, npc, activeQuest)
end

local acceptFromCharlys = quest:acceptOffer('processEventCharlysStart', 'Cul300')

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Charlys'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromCharlys,
            },
        },
    },
}

quest.sections =
{
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Charlys'] = quest:progressEvent('processEvent010'),

            onFinish =
            {
                ['processEvent010'] = quest:advanceOnFinish('charlys:briefed', 5),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Prudentia'] = quest:progressEvent('processEvent012'),

            onFinish =
            {
                ['processEvent012'] = quest:advanceOnFinish('prudentia:heard', 10),
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 10 and isLeadPending(player, prog, activeQuest)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Charlys'] = { onTrigger = newFlagOnTrigger('Led') },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 10 and isQuestionPending(player, prog, activeQuest)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Deaustie'] = { onTrigger = newFlagOnTrigger('Questioned') },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 10 and isTailorWaiting(player, prog, activeQuest)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Cul300_Thickset_Tailor'] = quest:progressEvent('processEvent014'),

            onFinish =
            {
                ['processEvent014'] = quest:advanceOnFinish('tailor:met', 15),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 15
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Cul300_Thickset_Tailor'] = { onTrigger = tailorOnTrigger },

            onFinish =
            {
                ['processEvent020'] = quest:advanceOnFinish('parley:won', 25),
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 25
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Charlys'] = quest:progressEvent('processEvent025'),

            onFinish =
            {
                ['processEvent025'] = quest:advanceOnFinish('report:made', 30),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Cul300_Alley_Trigger'] = { onPush = quest:progressEvent('processEvent030') },

            onFinish =
            {
                ['processEvent030'] = quest:advanceOnFinish('alley:resolved', 35),
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 35 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Charlys'] = quest:progressEvent('processEvent035'),

            onFinish =
            {
                ['processEvent035'] = charlysRewardOnFinish,
            },
        },
    },
}

return quest
