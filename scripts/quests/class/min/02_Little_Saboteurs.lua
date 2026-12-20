-----------------------------------
-- Quest: Little Saboteurs
-- Quest ID: 110461
-- Quest Actor: Min300
-- Wiki: https://bahamut.miraheze.org/wiki/Little_Saboteurs
-- Seq 0: V'korolon's briefing at the Roost
-- Seq 5: the chocobo carriage driver's clue
-- Seq 7: the Parley with the chocobo carriage driver
-- Seq 13: the report to the twins by linkpearl
-- Seq 14: the buried box in the Longroot flower field
-- Seq 20: Linette's interim report
-- Seq 25: Nenekko's arrival at Eshtaime's Lapidaries
-- Seq 30: Nenekko's feelings
-- Seq 35: Linette's warning
-- Seq 40: the Echo on Popokkuli and Seserukka
-----------------------------------

local quest = Quest:new(bahamut.quest.class.miner.LITTLE_SABOTEURS)

quest.flags =
{
    ParleyWon = 0,
    ParleyTutorialSeen = 1,
    ParleyWinSeen = 2,
    EchoedPopokkuli = 3,
}

quest.rewards =
{
    ['roost:briefed'] = { npcLinkshells = { bahamut.npcLinkshell.AMAJINA_SONS_MINERAL_CONCERN } },
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.miner.A_PIECE_OF_HISTORY)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 40
end

-- 51050 "Target [$E8(2)] and select Parley from the interaction menu."
local parleyTargetMessageId = 51050

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.VKOROLON, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.littleSaboteurs.VKOROLON },
    },

    [5] =
    {
        enpcs = { { enpc = bahamut.enpcClass.CHOCOBO_CARRIAGE_DRIVER, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.littleSaboteurs.CHOCOBO_CARRIAGE_DRIVER },
    },

    [7] =
    {
        enpcs = { { enpc = bahamut.enpcClass.CHOCOBO_CARRIAGE_DRIVER, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.littleSaboteurs.CHOCOBO_CARRIAGE_DRIVER },
    },

    -- The twins are reached by linkpearl, so no actor or marker is lit.
    [13] = {},

    [14] =
    {
        enpcs = { { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Min300_Buried_Box' } },
        markers = { bahamut.journalMarker.littleSaboteurs.OBJECTIVE },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LINETTE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.littleSaboteurs.LINETTE },
    },

    [25] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NENEKKO, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.littleSaboteurs.OBJECTIVE2 },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.NENEKKO, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.littleSaboteurs.NENEKKO },
    },

    [35] =
    {
        enpcs = { { enpc = bahamut.enpcClass.LINETTE, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.littleSaboteurs.LINETTE2 },
    },

    [40] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.POPOKKULI, icon = bahamut.questIcon.MAP },
            { enpc = bahamut.enpcClass.SESERUKKA, icon = bahamut.questIcon.MAP },
        },

        markers =
        {
            bahamut.journalMarker.littleSaboteurs.POPOKKULI,
            bahamut.journalMarker.littleSaboteurs.SESERUKKA,
        },
    },
}

-- Row 1201 of xtx/negotiationTable reads "Little Saboteurs". The topics are
-- chosen by the server, since no ledger shows this board.
bahamut.parley.register('Min300_Coach_Driver',
    {
        negotiationRow = 1201,
        displayNameId = bahamut.displayName.CHOCOBO_CARRIAGE_DRIVER,
        topics =
        {
            bahamut.parley.topic.MINERS,
            bahamut.parley.topic.BOTANISTS,
            bahamut.parley.topic.FISHERS,
            bahamut.parley.topic.GOLDSMITHS,
            bahamut.parley.topic.ALCHEMISTS,
            bahamut.parley.topic.ARMORERS,
            bahamut.parley.topic.ULDAHN_HISTORY,
            bahamut.parley.topic.EARTH_CRYSTAL,
            bahamut.parley.topic.GIL,
        },
        canParley = function(player)
            return player:hasQuest(bahamut.quest.class.miner.LITTLE_SABOTEURS) and
                quest:getProg(player) == 7 and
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

-- The read has no text row to show, so it only closes the glow and plays the transition scene.
quest.onNpcLS = function(player, activeQuest, from, msgStep)
    if from == bahamut.npcLinkshell.AMAJINA_SONS_MINERAL_CONCERN and quest:getProg(player) == 13 then
        callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent020')
        -- The message stays armed until the move lands, so a lost scene can be read again.
        if not bahamut.quest.isSameRun(quest, player, activeQuest, 13) then
            player:endEvent()
            return
        end

        local result = quest:transition(player,
            {
                milestone = 'pearl:reported',
                prog = { from = 13, to = 14 },
                journal = { phase = 14 },
                cause = 'coroutineComplete',
            })
        if result == 'applied' then
            activeQuest:endOfNpcLsMsgs()
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

local function driverOnTrigger(player, npc, activeQuest)
    if quest:getFlag(activeQuest, 'ParleyWon') then
        return quest:progressEvent('processEvent017')
    end

    player:sendGameMessage(getWorldMaster(), parleyTargetMessageId, bahamut.messageType.SYSTEM,
        0, bahamut.displayName.CHOCOBO_CARRIAGE_DRIVER)
    return quest:progressEvent('processEvent013')
end

local function driverVictoryOnFinish(player, npc, activeQuest)
    if quest:advanceHandler(quest:advance('parley:won', 13))(player, npc, activeQuest) == 'applied' then
        activeQuest:newNpcLsMsg(bahamut.npcLinkshell.AMAJINA_SONS_MINERAL_CONCERN)
    end
end

-- Each Echo asks first, and only a yes counts.
local function popokkuliEchoOnFinish(player, npc, activeQuest, eventName, cause, result)
    if result == 1 then
        quest:setFlag(activeQuest, 'EchoedPopokkuli', true)
    end
end

local completeForSeserukka = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 40 },
        journal = { phase = 40 },
        complete = true,
    })

local function seserukkaEchoOnFinish(player, npc, activeQuest, eventName, cause, result)
    -- The reward answers only while the player is again a Miner of the offer
    -- level; a class change pauses the quest instead of paying the new active class.
    if result ~= 1 or not quest:meetsLevelRequirement(player) then
        return
    end

    local progFrom = quest:getProg(player)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', quest.rewards['completion:event'].exp, 1, 1, 2)
    -- A run replaced during the scene must not be settled.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or not quest:meetsLevelRequirement(player) then
        return
    end

    completeForSeserukka(player, npc, activeQuest)
end

local acceptFromLinette = quest:acceptOffer('processEventLinetteStart', 'Min300')

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH_209] =
        {
            ['Linette'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromLinette,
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

        [bahamut.zone.GRIDANIA] =
        {
            ['Vkorolon'] = quest:progressEvent('processEvent010'),

            onFinish =
            {
                ['processEvent010'] = quest:advanceOnFinish('roost:briefed', 5),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Min300_Coach_Driver'] = quest:progressEvent('processEvent013'),

            onFinish =
            {
                ['processEvent013'] = quest:advanceOnFinish('driver:clue', 7),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 7
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Min300_Coach_Driver'] = { onTrigger = driverOnTrigger },

            onFinish =
            {
                ['processEvent017'] = driverVictoryOnFinish,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 14
        end,

        [bahamut.zone.SOUTH_SHROUD] =
        {
            ['Min300_Buried_Box'] = { onPush = quest:advanceAndEnd('box:found', 20) },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Linette'] = quest:progressEvent('processEvent025'),

            onFinish =
            {
                ['processEvent025'] = quest:advanceOnFinish('linette:interim', 25),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 25
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Min300_Nenekko_Eshtaime'] = quest:progressEvent('processEvent030'),

            onFinish =
            {
                ['processEvent030'] = quest:advanceOnFinish('nenekko:arrival', 30),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Min300_Nenekko_Eshtaime'] = quest:progressEvent('processEvent040'),

            onFinish =
            {
                ['processEvent040'] = quest:advanceOnFinish('nenekko:feelings', 35),
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 35
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Linette'] = quest:progressEvent('processEvent050'),

            onFinish =
            {
                ['processEvent050'] = quest:advanceOnFinish('linette:warning', 40),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Popokkuli'] = quest:progressEvent('processEvent060'),

            onFinish =
            {
                ['processEvent060'] = popokkuliEchoOnFinish,
            },
        },
    },

    -- Seserukka's Echo closes the quest, so it waits for Popokkuli's.
    {
        check = function(player, prog, activeQuest)
            return prog == 40 and quest:getFlag(activeQuest, 'EchoedPopokkuli') and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Seserukka'] = quest:progressEvent('processEvent070'),

            onFinish =
            {
                ['processEvent070'] = seserukkaEchoOnFinish,
            },
        },
    },
}

return quest
