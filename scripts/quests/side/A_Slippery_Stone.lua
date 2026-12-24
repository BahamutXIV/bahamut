-----------------------------------
-- Quest: A Slippery Stone
-- Quest ID: 110737
-- Quest Actor: Etc3g3
-- Wiki: https://bahamut.miraheze.org/wiki/A_Slippery_Stone
-- Seq 0: Take Miounne's errand to Lionnellais
-- Seq 1: Carry it on to Hasthwab in Limsa Lominsa
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.A_SLIPPERY_STONE)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 500,
        items = { { itemId = bahamut.item.COTTON_TABARD } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

-- Abandoning hands the errand back to Miounne and takes the markers off the
-- two contacts, who only carry one while the errand is running.
quest.onAbandonQuest = function(player)
    local miounne = getWorldManager():getActorInWorldByUniqueId('Miounne')
    local lionnellais = getWorldManager():getActorInWorldByUniqueId('Lionnellais')
    local hasthwab = getWorldManager():getActorInWorldByUniqueId('Hasthwab')
    if miounne ~= nil and quest.canAcceptQuest(player) then
        miounne:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if lionnellais ~= nil then
        lionnellais:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end

    if hasthwab ~= nil then
        hasthwab:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local advanceToHasthwab = quest:transition(
    {
        milestone = 'event:processEvent_005',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local passReward = { items = { { itemId = bahamut.item.AIRSHIP_PASS_GRD_LMS } } }

-- The airship pass rides on the offer itself, so accepting is the action that
-- hands it over rather than the first section. An accept has no reward step,
-- so room is checked at the accept and a full bag keeps the offer open.
local function acceptFromMiounne(player, npc)
    return quest:sequence(
        quest:event('processEventMIOUNNEStart'):actor(getStaticActor('Etc3g3')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if bahamut.questReward.check(acceptingPlayer, passReward) ~= bahamut.invError.SUCCESS then
                return true
            end

            if acceptingPlayer:addQuest(bahamut.quest.side.A_SLIPPERY_STONE) == false then
                return true
            end

            acceptingPlayer:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM, bahamut.messageType.SYSTEM, bahamut.item.AIRSHIP_PASS_GRD_LMS)
            acceptingPlayer:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(bahamut.item.AIRSHIP_PASS_GRD_LMS, 1, 1)
            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            return true
        end))
end

-- Lionnellais keeps his marker until the errand has actually moved on, so the
-- clear rides on the transition applying rather than on the event finishing.
local function visitLionnellais(player, npc)
    if advanceToHasthwab(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToHasthwab = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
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
    -- Find Lionnellais at the airship landing. The errand reminder yields
    -- Miounne to the main scenario's ACTIVE-tier actions when both quests match.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Miounne'] = quest:progressEvent('processEvent_000'),
            ['Lionnellais'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_005'):expect(1),
            },

            onFinish =
            {
                ['processEvent_005'] = visitLionnellais,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Hasthwab'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = turnInToHasthwab,
            },
        },
    },
}

return quest
