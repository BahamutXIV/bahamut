-----------------------------------
-- Quest: Here There Be Pirates
-- Quest ID: 110061
-- Quest Actor: Pgl300
-- Wiki: https://bahamut.miraheze.org/wiki/Here_There_Be_Pirates
-- Seq 0: Waekbyrt in Limsa Lominsa
-- Seq 20: Mytesyn's Kraken key
-- Seq 30: the boarding of the Kraken
-- Seq 40: Titinin inspects the mold
-- Seq 50: Titinin's verdict on the mold
-- Seq 60: the Echoes of Hurrey, Melisie and Halstein
-- Seq 90: Gagaruna's reward
-- Seq 100: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES, 'Quest/QuestDirectorPgl30001')

quest.flags =
{
    HurreyHeard = 0,
    MelisieHeard = 1,
    HalsteinHeard = 2,
}

quest.rewards =
{
    -- The guild linkpearl comes with the offer in retail; acceptance is no transition, so Waekbyrt carries it.
    ['waekbyrt:met'] = { npcLinkshells = { bahamut.npcLinkshell.PLATINUM_MIRAGE } },
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.pugilist.THE_HOUSE_ALWAYS_WINS)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 90
end

quest.contentAreas =
{
    kraken =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Pgl30001',
        content = 'SimpleContentPgl30001',
        contentZoneId = bahamut.zone.LIMSA_LOMINSA_230,
        from = 'currentArea',
    },
}

-- Calibration, not retail: the Kraken's deck entry; the deckhands line up ahead of it.
local krakenDeck = { x = -417.000, y = 41.200, z = 446.000, rot = 0.000 }

-- Mytesyn's own spawn, where the boarding returns.
local mytesynPost = { x = -435.200, y = 40.000, z = 207.070, rot = -1.900 }

-- Titinin's own spawn; his after-warp scenes land the player back beside him.
local titininPost = { x = -170.630, y = 190.010, z = 117.150, rot = -1.580 }

local isHurreyUnheard = quest:flagCheck(nil, 'HurreyHeard')

local isMelisieUnheard = quest:flagCheck(nil, 'MelisieHeard')

local isHalsteinUnheard = quest:flagCheck(nil, 'HalsteinHeard')

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.WAEKBYRT, icon = bahamut.questIcon.MAP },
            bahamut.enpcClass.GAGARUNA,
        },
        markers = { bahamut.journalMarker.hereThereBePirates.WAEKBYRT },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MYTESYN, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.hereThereBePirates.MYTESYN },
    },

    [30] =
    {
        enpcs = { { enpc = bahamut.enpcClass.MYTESYN, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.hereThereBePirates.OBJECTIVE },
    },

    [40] =
    {
        enpcs = { { enpc = bahamut.enpcClass.TITININ, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.hereThereBePirates.TITININ },
    },

    [50] =
    {
        enpcs = { { enpc = bahamut.enpcClass.TITININ, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.hereThereBePirates.TITININ },
    },

    [60] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.HURREY,   icon = bahamut.questIcon.MAP, when = isHurreyUnheard },
            { enpc = bahamut.enpcClass.MELISIE,  icon = bahamut.questIcon.MAP, when = isMelisieUnheard },
            { enpc = bahamut.enpcClass.HALSTEIN, icon = bahamut.questIcon.MAP, when = isHalsteinUnheard },
        },

        markers =
        {
            { marker = bahamut.journalMarker.hereThereBePirates.HURREY,   when = isHurreyUnheard },
            { marker = bahamut.journalMarker.hereThereBePirates.MELISIE,  when = isMelisieUnheard },
            { marker = bahamut.journalMarker.hereThereBePirates.HALSTEIN, when = isHalsteinUnheard },
        },
    },

    [90] =
    {
        enpcs = { { enpc = bahamut.enpcClass.GAGARUNA, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.hereThereBePirates.GAGARUNA },
    },
}

local questKeyItems =
{
    bahamut.item.BRONZE_KRAKEN_KEY,
    bahamut.item.COUNTERFEIT_CHIP_MOLD,
}

-- The key and the mold are this quest's props; neither outlives the run.
local function removeQuestKeyItems(player)
    bahamut.questItems.removeKeyItems(player, questKeyItems)
end

quest.onAbandonQuest = removeQuestKeyItems
quest.onCompleteQuest = removeQuestKeyItems

quest.onEventStarted = function(player, actor, triggerName)
    local activeQuest = player:getQuest(bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES)
    if activeQuest == nil then
        player:endEvent()
        return
    end

    -- questBaseRewardSeting lifts the loading veil noticeEvent armed.
    dismissNowLoadingVeil(player, activeQuest)
    player:endEvent()

    -- Each park can outlive the run that boarded, so each step goes on only
    -- while that run is still at the boarding step.
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return
    end

    -- The content group skips the zone-in derive, so the rows are derived here.
    activeQuest:updateENpcs()

    waitForSignal(bahamut.instance.outcomes.SimpleContentPgl30001.winSignal)
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) then
        return
    end

    kickEventContinue(player, actor, 'noticeEvent', 'noticeEvent')
    if not bahamut.quest.isSameRun(quest, player, activeQuest, 30) or
        quest:advanceTo(player, 40, 'deckhands:defeated') ~= 'applied' then
        return
    end

    -- The mold is the boarding's spoil; Titinin reissues it if it is lost.
    bahamut.questItems.giveKeyItem(player, bahamut.item.COUNTERFEIT_CHIP_MOLD)
    player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.UNBOUND_FROM_DUTY, bahamut.messageType.SYSTEM)
    player:endEvent()
    player:getZone():contentFinished()
    getWorldManager():changeZone(player, nil, 0, 15, mytesynPost.x, mytesynPost.y, mytesynPost.z, mytesynPost.rot, bahamut.zone.LIMSA_LOMINSA)
end

local gagarunaOfferOnTrigger = quest:offerStep('processEventGagarunaStart', 'Pgl300')

local function waekbyrtOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent020')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:advanceTo(player, 20, 'waekbyrt:met')
    end
end

-- The step waits on the key, so a full key item package retries on the next talk.
local function mytesynKeyOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent025')
    player:endEvent()
    if bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) and
        bahamut.questItems.giveKeyItem(player, bahamut.item.BRONZE_KRAKEN_KEY) then
        quest:advanceTo(player, 30, 'key:granted')
    end
end

-- A lost boarding keeps Prog 30, so the same talk opens the next attempt.
local function mytesynBoardingOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    if quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass') ~= 1 or
        not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        player:endEvent()
        return
    end

    quest:delegate(player, activeQuest, 'processEvent030')
    player:endEvent()
    if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        return
    end

    quest:enterContent(player, 'kraken', krakenDeck)
end

-- Each inspection scene fades in only after a warp, so each is its own step that
-- re-places the player beside Titinin.
local function newTitininSceneOnTrigger(eventName, to, milestone)
    return function(player, npc, activeQuest)
        local progFrom = quest:getProg(player)
        bahamut.questItems.giveKeyItem(player, bahamut.item.COUNTERFEIT_CHIP_MOLD)
        quest:delegate(player, activeQuest, eventName)
        player:endEvent()
        if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
            quest:advanceTo(player, to, milestone) ~= 'applied' then
            return
        end

        getWorldManager():changeZone(player, nil, 0, 15, titininPost.x, titininPost.y, titininPost.z, titininPost.rot, bahamut.zone.ULDAH)
    end
end

-- Each Echo sets its own flag; the last of the three opens Gagaruna's reward.
local function newEchoOnTrigger(eventName, flag)
    return function(player, npc, activeQuest)
        local progFrom = quest:getProg(player)
        local answer = quest:delegate(player, activeQuest, eventName)
        player:endEvent()
        if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
            return
        end

        quest:setFlag(activeQuest, flag, true)
        if quest:getFlag(activeQuest, 'HurreyHeard') and quest:getFlag(activeQuest, 'MelisieHeard') and
            quest:getFlag(activeQuest, 'HalsteinHeard') then
            quest:advanceTo(player, 90, 'echoes:heard')
        else
            activeQuest:updateENpcs()
        end
    end
end

local gagarunaRewardOnTrigger = quest:completeInScene('processEvent090', 100)

-- The prerequisite chain keeps one guild offer open at a time, so the tier never ties.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = gagarunaOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Waekbyrt'] = { onTrigger = waekbyrtOnTrigger },
        },
    },

    -- Story and side quests hold Mytesyn at the default tier.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Mytesyn'] = { onTrigger = mytesynKeyOnTrigger },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Mytesyn'] = { onTrigger = mytesynBoardingOnTrigger },
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Titinin'] = { onTrigger = newTitininSceneOnTrigger('processEvent040', 50, 'mold:inspected') },
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Titinin'] = { onTrigger = newTitininSceneOnTrigger('processEvent050', 60, 'mold:judged') },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 60 and isHurreyUnheard(player, prog, activeQuest)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Pgl300_Hurrey'] = { onTrigger = newEchoOnTrigger('processEvent060', 'HurreyHeard') },
        },
    },

    {
        check = function(player, prog, activeQuest)
            return prog == 60 and isMelisieUnheard(player, prog, activeQuest)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Melisie'] = { onTrigger = newEchoOnTrigger('processEvent070', 'MelisieHeard') },
        },
    },

    -- Freedom Isn't Free holds Halstein at the default tier.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog, activeQuest)
            return prog == 60 and isHalsteinUnheard(player, prog, activeQuest)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Halstein'] = { onTrigger = newEchoOnTrigger('processEvent080', 'HalsteinHeard') },
        },
    },

    -- The Lancer quests hold Gagaruna at the default tier.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 90 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = gagarunaRewardOnTrigger,
            },
        },
    },
}

return quest
