-----------------------------------
-- Quest: Cutthroat Prices
-- Quest ID: 110728
-- Quest Actor: Etc3u3
-- Wiki: https://bahamut.miraheze.org/wiki/Cutthroat_Prices
-- Seq 0: Take Momodi's errand to Stangyth
-- Seq 1: Carry it on to Hasthwab in Limsa Lominsa
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.CUTTHROAT_PRICES)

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

-- Abandoning hands the errand back to Momodi and takes the markers off the
-- two contacts, who only carry one while the errand is running.
quest.onAbandonQuest = function(player)
    local momodi = getWorldManager():getActorInWorldByUniqueId('Momodi')
    local stangyth = getWorldManager():getActorInWorldByUniqueId('Stangyth')
    local hasthwab = getWorldManager():getActorInWorldByUniqueId('Hasthwab')
    if momodi ~= nil and quest.canAcceptQuest(player) then
        momodi:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if stangyth ~= nil then
        stangyth:setQuestGraphic(player, bahamut.questGraphic.NONE)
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

local passReward = { items = { { itemId = bahamut.item.AIRSHIP_PASS_ULD_LMS } } }

-- The airship pass rides on the offer itself, so accepting is the action that
-- hands it over rather than the first section. An accept has no reward step,
-- so room is checked at the accept and a full bag keeps the offer open.
local function acceptFromMomodi(player, npc)
    return quest:sequence(
        quest:event('processEventMIOUNNEStart'):actor(getStaticActor('Etc3u3')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if bahamut.questReward.check(acceptingPlayer, passReward) ~= bahamut.invError.SUCCESS then
                return true
            end

            if acceptingPlayer:addQuest(bahamut.quest.side.CUTTHROAT_PRICES) == false then
                return true
            end

            acceptingPlayer:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_KEY_ITEM, bahamut.messageType.SYSTEM, bahamut.item.AIRSHIP_PASS_ULD_LMS)
            acceptingPlayer:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(bahamut.item.AIRSHIP_PASS_ULD_LMS, 1, 1)
            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            return true
        end))
end

-- Stangyth keeps his marker until the errand has actually moved on, so the
-- clear rides on the transition applying rather than on the event finishing.
local function visitStangyth(player, npc)
    if advanceToHasthwab(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToHasthwab = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromMomodi,
            },
        },
    },
}

-- Momodi and Hasthwab answer higher sections elsewhere, so these keep the
-- default tier instead of the active tier the literal would otherwise give.
quest.sections =
{
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Momodi'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.ULDAH_209] =
        {
            ['Stangyth'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_005'),
            },

            onFinish =
            {
                ['processEvent_005'] = visitStangyth,
            },
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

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
