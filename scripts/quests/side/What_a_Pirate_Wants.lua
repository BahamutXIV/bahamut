-----------------------------------
-- Quest: What a Pirate Wants
-- Quest ID: 110746
-- Quest Actor: Etc3l3
-- Wiki: https://bahamut.miraheze.org/wiki/What_a_Pirate_Wants
-- Seq 0: Collect the rum from Tefh Moshroca
-- Seq 1: Carry the rum to Hasthwab
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.WHAT_A_PIRATE_WANTS)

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
    return quest:getProg(player) == 1
end


-- Abandoning hands the errand back to Baderon and takes the markers off the
-- two ends of the delivery.
quest.onAbandonQuest = function(player)
    local baderon = getWorldManager():getActorInWorldByUniqueId('Baderon')
    local tefhMoshroca = getWorldManager():getActorInWorldByUniqueId('Tefh_Moshroca')
    local hasthwab = getWorldManager():getActorInWorldByUniqueId('Hasthwab')

    if baderon ~= nil and quest.canAcceptQuest(player) then
        baderon:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if tefhMoshroca ~= nil then
        tefhMoshroca:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end

    if hasthwab ~= nil then
        hasthwab:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromBaderon = quest:acceptOffer('processEventBADERONStart', 'Etc3l3')

-- The reserve is a normal-package item that the client announces as a key item,
-- so room is checked here and the grant stays with its message.
local rumReward = { items = { { itemId = bahamut.item.RADZ_AT_HAN_RESERVE } } }

local advanceToDelivery = quest:transition(
    {
        milestone = 'phase:rum',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local function collectRumFromTefh(player, npc)
    if bahamut.questReward.check(player, rumReward) ~= bahamut.invError.SUCCESS then
        return
    end

    if advanceToDelivery(player) == 'applied' then
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM, bahamut.messageType.SYSTEM, bahamut.item.RADZ_AT_HAN_RESERVE)
        player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(bahamut.item.RADZ_AT_HAN_RESERVE, 1, 1)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToHasthwab = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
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

-- Baderon answers higher-tier main scenario offers and turn-ins, so the
-- errand keeps the default tier instead of the active tier the literal would
-- otherwise give it.
quest.sections =
{
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Baderon'] = quest:progressEvent('processEvent_000'),
            ['Tefh_Moshroca'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_005'),
            },

            onFinish =
            {
                ['processEvent_005'] = collectRumFromTefh,
            },
        },

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Baderon'] = quest:progressEvent('processEvent_000'),
        },
    },

    -- Carry the rum to Hasthwab and collect. Hasthwab answers higher-tier
    -- sections of three other quests, so this section keeps its declared tier
    -- instead of taking the active tier the literal would otherwise give it.
    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Tefh_Moshroca'] = quest:progressEvent('processEvent_005_01'),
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
