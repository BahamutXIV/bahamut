-----------------------------------
-- Quest: Serenity, Purity, Sanctity
-- Quest ID: 111607
-- Quest Actor: Com0g7
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.twinAdder.SERENITY_PURITY_SANCTITY)

-- The native enlistment owner accepts, pays and completes in one transaction.
quest.settlement = 'native'

quest.canAcceptQuest = function(player)
    return player.gcCurrent == 0 and
        quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.maelstrom.AN_OFFICER_AND_A_WISE_MAN) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.THEIR_FINEST_HOUR) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.BURNING_MAN) and
        -- data/quests.yaml: Com0g7 requires the company's sixth quest.
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION)
end

-- xivl-client-scripts:docs/job-grand-company-event-contracts.md (Official enlistment presentation).
local function officerOnTrigger(player, npc)
    local activeQuest = player:hasQuest(quest.questId) and player:getQuest(quest.questId) or nil
    -- Answer 1 accepts the official-join widget.
    local answer = quest:event('processEventFulkeStart'):actor(getStaticActor('Com0g7')):expect(1):perform(player, npc)
    if answer.kind == Action.Outcome.Started then
        if activeQuest then
            if not bahamut.quest.isSameRun(quest, player, activeQuest, 0) then
                return true
            end
        elseif player:hasQuest(quest.questId) then
            return true
        end

        local outcome = player:enlistGrandCompany(bahamut.grandCompany.TWIN_ADDER)
        if outcome.applied then
            quest:event('processEventFulkeEnd', 0, 0):actor(getStaticActor('Com0g7')):perform(player, npc)
            npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end

    return true
end

quest.offers =
{
    {
        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] =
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
        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = officerOnTrigger,
            },
        },
    },
}

return quest
