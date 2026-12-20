-----------------------------------
-- Quest: Till Sea Swallows All
-- Quest ID: 111407
-- Quest Actor: Com0l7
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.maelstrom.TILL_SEA_SWALLOWS_ALL)

-- The native enlistment owner accepts, pays and completes in one transaction.
quest.settlement = 'native'

quest.canAcceptQuest = function(player)
    return player.gcCurrent == 0 and
        quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.BURNING_MAN) and
        -- data/quests.yaml: Com0l7 requires the company's sixth quest.
        player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.CERULEUM_SHOCK)
end

-- xivl-client-scripts:docs/job-grand-company-event-contracts.md (Official enlistment presentation).
local function officerOnTrigger(player, npc)
    local activeQuest = player:hasQuest(quest.questId) and player:getQuest(quest.questId) or nil
    -- Answer 1 accepts the official-join widget.
    local answer = quest:event('processEventGuincamStart'):actor(getStaticActor('Com0l7')):expect(1):perform(player, npc)
    if answer.kind == Action.Outcome.Started then
        if activeQuest then
            if not bahamut.quest.isSameRun(quest, player, activeQuest, 0) then
                return true
            end
        elseif player:hasQuest(quest.questId) then
            return true
        end

        local outcome = player:enlistGrandCompany(bahamut.grandCompany.MAELSTROM)
        if outcome.applied then
            quest:event('processEventGuincamEnd', 0, 0):actor(getStaticActor('Com0l7')):perform(player, npc)
            npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end

    return true
end

quest.offers =
{
    {
        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = officerOnTrigger,
            },
        },
    },
}

-- Accepted runs can retry the same native outcome.
quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0 and player.gcCurrent == 0
        end,
        [bahamut.zone.MAELSTROM_COMMAND] =
        {
            ['Storm_Guincum'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = officerOnTrigger,
            },
        },
    },
}

return quest
