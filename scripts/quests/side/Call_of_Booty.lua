-----------------------------------
-- Quest: Call of Booty
-- Quest ID: 110810
-- Quest Actor: Etc303
-- Wiki: https://bahamut.miraheze.org/wiki/Call_of_Booty
-- Seq 0: Take Hasthwab's word to Fongho
-- Seq 1: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.CALL_OF_BOOTY)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 500,
        items = { { itemId = bahamut.item.COTTON_SHEPHERDS_SLOPS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        (player:hasCompletedQuest(bahamut.quest.side.A_SLIPPERY_STONE) or
            player:hasCompletedQuest(bahamut.quest.side.WHAT_A_PIRATE_WANTS) or
            player:hasCompletedQuest(bahamut.quest.side.CUTTHROAT_PRICES))
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

-- Abandoning hands the errand back to Hasthwab and takes Fongho's marker
-- away, since he only carries one while the errand is running.
quest.onAbandonQuest = function(player)
    local hasthwab = getWorldManager():getActorInWorldByUniqueId('Hasthwab')
    local fongho = getWorldManager():getActorInWorldByUniqueId('Fongho')
    if hasthwab ~= nil and quest.canAcceptQuest(player) then
        hasthwab:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if fongho ~= nil then
        fongho:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local acceptFromHasthwab = quest:acceptOffer('processEventHASTHWABStart', 'Etc303')

local turnInToFongho = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Hasthwab'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromHasthwab,
            },
        },
    },
}

-- Hasthwab and Fongho answer higher sections elsewhere, so this keeps its
-- declared tier instead of the active tier the literal would otherwise give.
quest.sections =
{
    {
        priority = bahamut.questPriority.OFFER,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Hasthwab'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Fongho'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_005'),
            },

            onFinish =
            {
                ['processEvent_005'] = turnInToFongho,
            },
        },
    },
}

return quest
