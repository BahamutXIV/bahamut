-----------------------------------
-- Quest: Prophecy Inspection
-- Quest ID: 110841
-- Quest Actor: Etc5l3
-- Wiki: https://bahamut.miraheze.org/wiki/Prophecy_Inspection
-- Seq 0: Head for the Coffer & Coffin
-- Seq 5: Sprinkle Bomb Bane at every marked spot
-- Seq 10: Report to Alret
-----------------------------------

local quest = Quest:new(bahamut.quest.side.PROPHECY_INSPECTION)

quest.flags =
{
    SprinkledBane1 = 0,
    SprinkledBane2 = 1,
    SprinkledBane3 = 2,
    SprinkledBane4 = 3,
    SprinkledBane5 = 4,
}

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 1120,
        items = { { itemId = bahamut.item.MANDERVILLE_EARRING } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.side.MYSTERIES_OF_THE_RED_MOON)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 10
end

-- Hildibrand reaches the player through one contact in each starting city.
local cityContacts = { 'Kopuru_Fupuru', 'Vkorolon', 'Mytesyn' }

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.prophecyInspection.COFFER_AND_COFFIN } },

    [5] =
    {
        markers =
        {
            {
                marker = bahamut.journalMarker.prophecyInspection.BOMB_BANE_1,
                when = function(player) return not quest:getFlag(player, 'SprinkledBane1') end,
            },
            {
                marker = bahamut.journalMarker.prophecyInspection.BOMB_BANE_2,
                when = function(player) return not quest:getFlag(player, 'SprinkledBane2') end,
            },
            {
                marker = bahamut.journalMarker.prophecyInspection.BOMB_BANE_3,
                when = function(player) return not quest:getFlag(player, 'SprinkledBane3') end,
            },
            {
                marker = bahamut.journalMarker.prophecyInspection.BOMB_BANE_4,
                when = function(player) return not quest:getFlag(player, 'SprinkledBane4') end,
            },
            {
                marker = bahamut.journalMarker.prophecyInspection.BOMB_BANE_5,
                when = function(player) return not quest:getFlag(player, 'SprinkledBane5') end,
            },
        },
    },

    [10] = { markers = { bahamut.journalMarker.prophecyInspection.ALRET } },
}

quest.onAbandonQuest = function(player)
    for _, name in ipairs(cityContacts) do
        local contact = getWorldManager():getActorInWorldByUniqueId(name)
        if contact ~= nil and quest.canAcceptQuest(player) then
            contact:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
        end
    end
end

-- The unsealed memorandum is already in the key items bag: the Mysteries of
-- the Red Moon turn-in granted it, and that quest gates this offer.
local function newCityAccept(offerEvent)
    return function(player, npc)
        return quest:sequence(
            quest:event(offerEvent):actor(getStaticActor('Etc5l3')):expect(1),
            quest:lambda(function(acceptingPlayer)
                if acceptingPlayer:addQuest(bahamut.quest.side.PROPHECY_INSPECTION) == false then
                    return true
                end

                for _, name in ipairs(cityContacts) do
                    local contact = getWorldManager():getActorInWorldByUniqueId(name)
                    if contact ~= nil then
                        contact:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
                    end
                end

                return true
            end))
    end
end

-- The pumpkin patch scene plays inside the Coffer & Coffin instance.
local function warpToThePumpkinPatch(player)
    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', 5,
        -1732.891, 56.119, -307.285, -2.785)
end

local meetAlretInTheField = quest:transition(
    {
        milestone = 'scene:event',
        prog = { to = 5 },
        journal = { phase = 5 },
    })

local function enterTheCofferScene(player, npc, activeQuest, eventName, cause)
    if meetAlretInTheField(player) == 'applied' then
        attentionMessage(player, bahamut.gameMessage.OBTAIN_ITEM, bahamut.item.BOMB_BANE, 1)
    end

    warpToThePumpkinPatch(player)
end

local function countSprinkledBanes(player)
    local count = 0
    for bit = 1, 5 do
        if quest:getFlag(player, 'SprinkledBane' .. bit) then
            count = count + 1
        end
    end

    return count
end

local closeTheSprinkling = quest:transition(
    {
        milestone = 'objectives:complete',
        prog = { to = 10 },
        journal = { phase = 10 },
    })

-- The sprinkle event reports the running tally, so the count is taken before
-- the flag is recorded and includes the spot being sprinkled.
local function newBaneSprinkle(flag)
    return function(player, npc)
        return quest:progressEvent('processEvent_005_4', countSprinkledBanes(player) + 1, 5)
    end
end

local function recordSprinkle(flag)
    return function(player, npc)
        quest:setFlag(player, flag, true)
        if countSprinkledBanes(player) >= 5 then
            if closeTheSprinkling(player) == 'applied' then
                attentionMessage(player,
                    bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
            end
        end
    end
end

-- A sprinkled spot stops answering: the section only matches while its flag
-- is unset, and the fallback keeps a repeat push silent.
local function newBaneSection(npcName, flag)
    return
    {
        check = function(player, prog)
            return prog == 5 and not quest:getFlag(player, flag)
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            [npcName] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = newBaneSprinkle(flag),
            },

            onFinish =
            {
                ['processEvent_005_4'] = recordSprinkle(flag),
            },
        },
    }
end

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 11 },
        journal = { phase = 11 },
    })

local function turnInToAlret(player, npc)
    if advanceToCompletion(player) == 'applied' then
        player:completeQuest(bahamut.quest.side.PROPHECY_INSPECTION)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        getWorldManager():warpToPublicArea(player)
    end
end

quest.offers =
{
    {
        -- Kopuru Fupuru answers Mysteries of the Red Moon's offer tier first.
        priority = bahamut.questPriority.DEFAULT,

        [bahamut.zone.ULDAH_209] =
        {
            ['Kopuru_Fupuru'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = newCityAccept('processEventKOPURUStart'),
            },
        },
    },

    {
        -- These buckets belong to the earlier investigations while any of
        -- them is still open; this offer only matches once the chain is done.
        priority = bahamut.questPriority.FALLBACK,

        [bahamut.zone.GRIDANIA] =
        {
            ['Vkorolon'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = newCityAccept('processEventKOROLONStart'),
            },
        },

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Mytesyn'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = newCityAccept('processEventMYTESYNStart'),
            },
        },

        -- The inn beds mark where the retail quest reached the player: a
        -- login cutscene after resting. The beds carry the map marker only.
        [bahamut.zone.INN_ROOM] =
        {
            ['Inn_Limsa_Bed'] =
            {
                onSpawnGraphic = bahamut.questGraphic.MAP_ONLY,
                onTrigger = quest:noAction(),
            },

            ['Inn_Grid_Bed'] =
            {
                onSpawnGraphic = bahamut.questGraphic.MAP_ONLY,
                onTrigger = quest:noAction(),
            },

            ['Inn_Uld_Bed'] =
            {
                onSpawnGraphic = bahamut.questGraphic.MAP_ONLY,
                onTrigger = quest:noAction(),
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

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Coffer_Coffin_Push_Etc5l3'] =
            {
                onPush = quest:progressEvent('processEvent_005'),
                onFinish = { ['processEvent_005'] = enterTheCofferScene },
            },
        },
    },

    -- A later push through the tavern door re-enters the field directly.
    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Coffer_Coffin_Push_Etc5l3'] =
            {
                onPush = function(player)
                    warpToThePumpkinPatch(player)
                end,
            },

            ['Etc5l3_Hildibrand'] = quest:progressEvent('processEvent_005_1'),
            ['Etc5l3_Nashu'] = quest:progressEvent('processEvent_005_2'),
            ['Etc5l3_Alret'] = quest:progressEvent('processEvent_005_3'),
        },
    },

    newBaneSection('Etc5l3_Bomb_Bane_1', 'SprinkledBane1'),
    newBaneSection('Etc5l3_Bomb_Bane_2', 'SprinkledBane2'),
    newBaneSection('Etc5l3_Bomb_Bane_3', 'SprinkledBane3'),
    newBaneSection('Etc5l3_Bomb_Bane_4', 'SprinkledBane4'),
    newBaneSection('Etc5l3_Bomb_Bane_5', 'SprinkledBane5'),

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.WESTERN_THANALAN] =
        {
            ['Etc5l3_Hildibrand'] = quest:progressEvent('processEvent_005_1'),
            ['Etc5l3_Nashu'] = quest:progressEvent('processEvent_005_2'),

            ['Etc5l3_Alret'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_020'),
            },

            onFinish =
            {
                ['processEvent_020'] = turnInToAlret,
            },
        },
    },
}

return quest
