-----------------------------------
-- Quest: The House Always Wins
-- Quest ID: 110060
-- Quest Actor: Pgl200
-- Wiki: https://bahamut.miraheze.org/wiki/The_House_Always_Wins
-- Seq 0: Titinin's ledger
-- Seq 5: Esperaunce's Goldsmiths audience
-- Seq 10: the five Shiny Chips, then Esperaunce's coin return
-- Seq 15: the Wise Miser payment
-- Seq 25: the Pugilists Guild door
-- Seq 30: Lady Lewena's man sends the Pugilist against the Toothless Gladiator
-- Seq 35: the reward turn-in
-----------------------------------

local quest = Quest:new(bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS, 'Quest/QuestDirectorPgl20002')

quest.counters =
{
    esperaunceTally = 0, -- SEQ_005: Esperaunce talk tally (advances the phase at 3)
    titininAt15 = 1,     -- SEQ_015: 1 once Titinin has been talked to
    titininAt25 = 2,     -- SEQ_025: 1 once Titinin has been talked to
    dutyWon = 3,         -- SEQ_030: 1 once the Toothless Gladiator is defeated
}

-- SEQ_010: one flag per Shiny Chip actor, so each chip counts once per run.
quest.flags =
{
    Coin1 = 0,
    Coin2 = 1,
    Coin3 = 2,
    Coin4 = 3,
    Coin5 = 4,
}

quest.rewards =
{
    ['completion:event'] = { exp = 1760 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.mainScenario.FADE_TO_WHITE)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 35
end

local function isTitininHeardAt15(player, prog, activeQuest)
    return activeQuest:getCounter(quest.counters.titininAt15) == 1
end

local function isTitininHeardAt25(player, prog, activeQuest)
    return activeQuest:getCounter(quest.counters.titininAt25) == 1
end

quest.contentAreas =
{
    duel =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Pgl20002',
        content = 'SimpleContentPgl20002',
        contentZoneId = bahamut.zone.ULDAH_209,
        from = 'currentArea',
    },
}

-- Singleton's own spawn (sql/actor_spawn_locations.sql row 224), where the duel is entered.
local duelEntry = { x = -191.980, y = 194.600, z = 181.330, rot = 1.060 }

-- Where the win returns the player, beside Singleton.
local duelReturn = { x = -192.000, y = 194.500, z = 193.785, rot = 3.000 }

local coinFlags = { 'Coin1', 'Coin2', 'Coin3', 'Coin4', 'Coin5' }

local function coinCount(activeQuest)
    local count = 0
    for _, flag in ipairs(coinFlags) do
        if quest:getFlag(activeQuest, flag) then
            count = count + 1
        end
    end

    return count
end

-- A collected chip drops out of the phase rows, so it cannot be pushed again.
local function newCoinRow(coin)
    local isUncollected = function(player, prog, activeQuest)
        return not quest:getFlag(activeQuest, coinFlags[coin])
    end

    return
    {
        enpc = bahamut.enpcClass.PGL_COIN_OBJECTIVE,
        icon = bahamut.questIcon.HIDE,
        talk = false,
        push = isUncollected,
        when = isUncollected,
        uniqueId = 'Pgl200_Coin_' .. coin,
    }
end

local pglCrowdOpen =
{
    [bahamut.enpcClass.GAGARUNA] = 'processEvent005_2',
    [bahamut.enpcClass.IPAGHLO] = 'processEvent005_3',
    [bahamut.enpcClass.HALSTEIN] = 'processEvent005_4',
    [bahamut.enpcClass.MELISIE] = 'processEvent005_5',
    [bahamut.enpcClass.HEIBERT] = 'processEvent005_6',
    [bahamut.enpcClass.GUNNULF] = 'processEvent005_7',
    [bahamut.enpcClass.SHAMANI_LOHMANI] = 'processEvent005_8',
}

local pglCrowdClose =
{
    [bahamut.enpcClass.GAGARUNA] = 'processEvent060_2',
    [bahamut.enpcClass.IPAGHLO] = 'processEvent060_3',
    [bahamut.enpcClass.HALSTEIN] = 'processEvent060_4',
    [bahamut.enpcClass.MELISIE] = 'processEvent060_5',
    [bahamut.enpcClass.HEIBERT] = 'processEvent060_6',
    [bahamut.enpcClass.GUNNULF] = 'processEvent060_7',
    [bahamut.enpcClass.SHAMANI_LOHMANI] = 'processEvent060_8',
}

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TITININ, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.GAGARUNA,
            bahamut.enpcClass.MELISIE,
            bahamut.enpcClass.GUNNULF,
            bahamut.enpcClass.SHAMANI_LOHMANI,
            bahamut.enpcClass.HALSTEIN,
            bahamut.enpcClass.HEIBERT,
            bahamut.enpcClass.IPAGHLO,
        },

        markers = { bahamut.journalMarker.theHouseAlwaysWins.TITININ },
    },

    [5] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.ESPERAUNCE,       icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.TITININ,
            bahamut.enpcClass.GAGARUNA,
            bahamut.enpcClass.SULTRY_STRUMPET,
            bahamut.enpcClass.BEAUTEOUS_BEAUTY,
            { enpc = bahamut.enpcClass.GSM_DOOR_TRIGGER, talk = false,                push = true },
            { enpc = bahamut.enpcClass.PRIVAREA_EXIT,    talk = false,                push = true },
        },

        markers = { bahamut.journalMarker.theHouseAlwaysWins.ESPERAUNCE },
    },

    -- Reached mid-instance on the third Esperaunce talk, still inside the
    -- goldsmiths hall awaiting the payoff talk. The doors stay armed so a
    -- player who leaves mid-errand is never stranded.
    [10] =
    {
        enpcs =
        {
            bahamut.enpcClass.ESPERAUNCE,
            bahamut.enpcClass.SULTRY_STRUMPET,
            bahamut.enpcClass.BEAUTEOUS_BEAUTY,
            { enpc = bahamut.enpcClass.GSM_DOOR_TRIGGER, talk = false, push = true },
            { enpc = bahamut.enpcClass.PRIVAREA_EXIT,    talk = false, push = true },
            newCoinRow(1),
            newCoinRow(2),
            newCoinRow(3),
            newCoinRow(4),
            newCoinRow(5),
        },

        markers = { bahamut.journalMarker.theHouseAlwaysWins.OBJECTIVE },
    },

    [15] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.NAIDA_ZAMAIDA, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.TITININ,
            bahamut.enpcClass.GAGARUNA,
        },

        markers = { { marker = bahamut.journalMarker.theHouseAlwaysWins.NAIDA_ZAMAIDA, when = isTitininHeardAt15 } },
    },

    [25] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.PGL_DOOR_TRIGGER, talk = false, push = true },
            bahamut.enpcClass.TITININ,
            bahamut.enpcClass.GAGARUNA,
        },

        markers = { { marker = bahamut.journalMarker.theHouseAlwaysWins.OBJECTIVE2, when = isTitininHeardAt25 } },
    },

    [30] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SINGLETON, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.TITININ,
            bahamut.enpcClass.GAGARUNA,
        },

        markers = { bahamut.journalMarker.theHouseAlwaysWins.SINGLETON },
    },

    [35] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.TITININ, icon = bahamut.questIcon.PLATE },
            bahamut.enpcClass.GAGARUNA,
            bahamut.enpcClass.MELISIE,
            bahamut.enpcClass.GUNNULF,
            bahamut.enpcClass.SHAMANI_LOHMANI,
            bahamut.enpcClass.HALSTEIN,
            bahamut.enpcClass.HEIBERT,
            bahamut.enpcClass.IPAGHLO,
        },

        markers = { bahamut.journalMarker.theHouseAlwaysWins.TITININ2 },
    },
}

quest.getJournalInformation = function(player, activeQuest)
    return 0,
        activeQuest:getCounter(quest.counters.titininAt15),
        activeQuest:getCounter(quest.counters.titininAt25),
        activeQuest:getCounter(quest.counters.dutyWon)
end

quest.onStart = function(player, activeQuest)
    quest:transition(player,
        {
            milestone = 'quest:start',
            prog = { from = quest:getProg(player), to = 0 },
            journal = { phase = 0 },
            -- onStart runs on the resume of the scene that offered the quest.
            cause = 'coroutineComplete',
        })
end

-- Each chip actor names its own flag; any other actor name collects nothing.
local function coinOfActor(npc)
    local name = bahamut.npc.foldActorName(npc:getName())
    return tonumber(string.match(name, '^pgl200_coin_([1-5])$'))
end

local function collectCoin(player, activeQuest, npc)
    local coin = coinOfActor(npc)
    player:endEvent()
    if coin == nil or quest:getFlag(activeQuest, coinFlags[coin]) then
        return
    end

    quest:setFlag(activeQuest, coinFlags[coin], true)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM,
        bahamut.messageType.SYSTEM, bahamut.item.SHINY_CHIP, 1)
    if coinCount(activeQuest) == #coinFlags then
        attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
    end

    activeQuest:updateENpcs()
end

-- A lost duel keeps Prog 30, so the same talk opens the next attempt.
local function launchDuel(player, activeQuest)
    local progFrom = quest:getProg(player)
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'duel', duelEntry)
end

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    -- Each park can outlive the run that entered the duel, so each step goes on
    -- only while that run is still at the duel step.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentPgl20002.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return
    end

    quest:delegate(player, activeQuest, 'processEvent060')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return
    end

    activeQuest:setCounter(quest.counters.dutyWon, 1)
    if quest:advanceTo(player, 35, 'lewena:paid') ~= 'applied' then
        return
    end

    activeQuest:updateENpcs()
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM,
        bahamut.messageType.SYSTEM, bahamut.item.LADY_LEWENAS_GIL, 1)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, duelReturn.x, duelReturn.y, duelReturn.z, duelReturn.rot, bahamut.zone.ULDAH_209)
end

quest.onPush = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    -- Both doors answer identically at SEQ_005 and at SEQ_010, the two
    -- phases the goldsmiths hall keeps them armed for.
    if sequence == 5 or sequence == 10 then
        if classId == bahamut.enpcClass.GSM_DOOR_TRIGGER then
            player:endEvent()
            getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 9, -121.990, 201.500, 257.620, 0.000)
            return
        elseif classId == bahamut.enpcClass.PRIVAREA_EXIT then
            player:endEvent()
            getWorldManager():warpToPublicArea(player)
            return
        elseif classId == bahamut.enpcClass.PGL_COIN_OBJECTIVE and sequence == 10 then
            collectCoin(player, activeQuest, npc)
            return
        end
    elseif sequence == 25 then
        if classId == bahamut.enpcClass.PGL_DOOR_TRIGGER then
            quest:delegate(player, activeQuest, 'processEvent050')
            quest:advanceTo(player, 30, 'lewena:heard')
            player:endEvent()
            return
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

quest.onTalk = function(player, activeQuest, npc)
    local sequence = quest:getProg(player)
    local classId = npc:getActorClassId()

    if sequence == 65535 then
        if classId == bahamut.enpcClass.GAGARUNA then
            local result = callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEventGagarunaStart')
            if result == 1 then
                player:endEvent()
                player:addQuest(bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS, true)
                return
            end

            player:endEvent()
            return
        end
    elseif sequence == 0 then
        if classId == bahamut.enpcClass.TITININ then
            quest:delegate(player, activeQuest, 'processEvent010')
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM,
                bahamut.messageType.SYSTEM, bahamut.item.PLATINUM_MIRAGE_LEDGER, 1)
            quest:advanceTo(player, 5, 'ledger:received')
        else
            quest:delegateChatter(player, activeQuest, classId, pglCrowdOpen)
        end
    elseif sequence == 5 then
        if classId == bahamut.enpcClass.ESPERAUNCE then
            local talkCount = activeQuest:getCounter(quest.counters.esperaunceTally) + 1
            if talkCount == 1 then
                player:sendGameMessage(activeQuest, 117, bahamut.messageType.SYSTEM)
                activeQuest:incrementCounter(quest.counters.esperaunceTally, 1)
            elseif talkCount == 2 then
                player:sendGameMessage(activeQuest, 118, bahamut.messageType.SYSTEM)
                activeQuest:incrementCounter(quest.counters.esperaunceTally, 1)
            else
                quest:delegate(player, activeQuest, 'processEvent020')
                quest:advanceTo(player, 10, 'goldsmiths:audience')
            end
        elseif classId == bahamut.enpcClass.TITININ then
            quest:delegate(player, activeQuest, 'processEvent010_2')
        elseif classId == bahamut.enpcClass.GAGARUNA then
            quest:delegate(player, activeQuest, 'processEvent010_3')
        elseif classId == bahamut.enpcClass.SULTRY_STRUMPET then
            quest:delegate(player, activeQuest, 'processEvent010_4')
        elseif classId == bahamut.enpcClass.BEAUTEOUS_BEAUTY then
            quest:delegate(player, activeQuest, 'processEvent010_5')
        end
    elseif sequence == 10 then
        if classId == bahamut.enpcClass.ESPERAUNCE then
            -- The return needs every chip of this run; an earlier run's chips were cleared with it.
            if coinCount(activeQuest) < #coinFlags then
                player:endEvent()
                return
            end

            quest:delegate(player, activeQuest, 'processEvent020_2')
            quest:delegate(player, activeQuest, 'processEvent030')
            quest:advanceTo(player, 15, 'coins:returned')
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM,
                bahamut.messageType.SYSTEM, bahamut.item.KING_OF_PLOTSS_GIL, 1)
            player:endEvent()
            getWorldManager():warpToPublicArea(player)
            return
        elseif classId == bahamut.enpcClass.SULTRY_STRUMPET then
            quest:delegate(player, activeQuest, 'processEvent020_3')
        elseif classId == bahamut.enpcClass.BEAUTEOUS_BEAUTY then
            quest:delegate(player, activeQuest, 'processEvent020_4')
        end
    elseif sequence == 15 then
        if classId == bahamut.enpcClass.NAIDA_ZAMAIDA then
            quest:delegate(player, activeQuest, 'processEvent040')
            quest:advanceTo(player, 25, 'miser:paid')
            player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM,
                bahamut.messageType.SYSTEM, bahamut.item.WISE_MISERS_GIL, 1)
        elseif classId == bahamut.enpcClass.TITININ then
            quest:delegate(player, activeQuest, 'processEvent030_2')
            activeQuest:setCounter(quest.counters.titininAt15, 1)
        elseif classId == bahamut.enpcClass.GAGARUNA then
            quest:delegate(player, activeQuest, 'processEvent030_3')
        end
    elseif sequence == 25 then
        if classId == bahamut.enpcClass.TITININ then
            quest:delegate(player, activeQuest, 'processEvent040_2')
            activeQuest:setCounter(quest.counters.titininAt25, 1)
        elseif classId == bahamut.enpcClass.GAGARUNA then
            quest:delegate(player, activeQuest, 'processEvent040_3')
        end
    elseif sequence == 30 then
        if classId == bahamut.enpcClass.SINGLETON then
            -- The confirm only opens the duel; Prog 35 waits on the Toothless Gladiator's defeat.
            local result = callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent050_4')
            if result == 1 then
                launchDuel(player, activeQuest)
                return
            end
        elseif classId == bahamut.enpcClass.TITININ then
            quest:delegate(player, activeQuest, 'processEvent050_2')
        elseif classId == bahamut.enpcClass.GAGARUNA then
            quest:delegate(player, activeQuest, 'processEvent050_3')
        end
    elseif sequence == 35 then
        if classId == bahamut.enpcClass.TITININ then
            -- The turn-in waits for the Pugilist; another class gets no reward scene.
            if not quest:meetsLevelRequirement(player) then
                player:endEvent()
                return
            end

            quest:delegate(player, activeQuest, 'processEvent070')
            callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', 200, 2)
            if not quest:meetsLevelRequirement(player) or quest:advanceTo(player, 35, 'completion:event') ~= 'applied' then
                player:endEvent()
                return
            end

            player:endEvent()
            player:completeQuest(activeQuest)
            return
        else
            quest:delegateChatter(player, activeQuest, classId, pglCrowdClose)
        end
    end

    player:endEvent()
    activeQuest:updateENpcs()
end

local completeForTitinin = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 35 },
        journal = { phase = 35 },
    })

local function titininTurnInOnFinish(player, npc, activeQuest)
    -- The turn-in answers only while the player is again a Pugilist of the offer
    -- level; a class change pauses the quest instead of paying the new active class.
    if not quest:meetsLevelRequirement(player) then
        return
    end

    -- Apply the transition only after the reward dialog resumes.
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'sqrwa', 200, 2)
    if quest:meetsLevelRequirement(player) and completeForTitinin(player, npc, activeQuest) == 'applied' then
        player:completeQuest(bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local function acceptFromGagaruna(player, npc)
    return quest:sequence(
        quest:event('processEventGagarunaStart'):actor(getStaticActor('Pgl200')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS, true) == false then
                return true
            end

            quest.onStart(acceptingPlayer, acceptingPlayer:getQuest(bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS))
            return true
        end))
end

quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromGagaruna,
            },
        },
    },
}

quest.sections =
{
    -- No other quest claims Titinin, so the turn-in sits at the sections
    -- default tier.
    {
        check = function(player, prog)
            return prog == 35 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Titinin'] = quest:progressEvent('processEvent070'),

            onFinish =
            {
                ['processEvent070'] = titininTurnInOnFinish,
            },
        },
    },
}

return quest
