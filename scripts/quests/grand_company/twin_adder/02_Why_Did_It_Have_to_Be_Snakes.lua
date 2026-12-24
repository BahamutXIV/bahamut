-----------------------------------
-- Quest: Why Did It Have to Be Snakes
-- Quest ID: 111602
-- Quest Actor: Com0g2
-- Seq 0: Fulke's seal reward, retrying until it fits
-- Seq 1: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES)

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 111602).
    -- xivl-client-data:docs/grand-company-reward-rows.md (quest_new_reward row 111602).
    ['completion:event'] = { exp = 1100, seal_company = bahamut.grandCompany.TWIN_ADDER, seal_amount = 250 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.twinAdder.BREAKING_THE_SEALS)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.SERPENT_LIEUTENANT_FULKE, icon = bahamut.questIcon.PLATE },
        },

        markers = { bahamut.journalMarker.whyDidItHaveToBeSnakes.FULKE },
    },

    [1] = {},
}

local function completeForFulke(player, npc, accepted)
    local questId = bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES
    -- A paid milestone only retries completion. Otherwise refuse before End
    -- shows a seal total the wallet cannot take.
    if quest:getCharVar(player, 'Milestone:completion:event') == 0 and
        bahamut.questReward.check(player, quest.rewards['completion:event']) ~= bahamut.invError.SUCCESS then
        npc:setQuestGraphic(player, bahamut.questGraphic.COMPLETE)
        -- A fresh acceptance still needs phase zero's reward flag and marker.
        if accepted and quest:transition(player,
                {
                    milestone = 'quest:start',
                    prog = { from = quest:getProg(player), to = 0 },
                    journal = { phase = 0 },
                    cause = 'coroutineComplete',
                }) == 'applied' then
            bahamut.quest.refreshENpcs(player:getQuest(questId))
        end

        return true
    end

    -- The transition follows End's resume, so it records against a finished coroutine.
    quest:event('processEventFulkeEnd'):actor(getStaticActor('Com0g2')):perform(player, npc)
    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = quest:getProg(player), to = 1 },
            journal = { phase = 1 },
            cause = 'coroutineComplete',
            complete = true,
        })
    if result == 'applied' or result == 'alreadyApplied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end

    return true
end

-- Event names: xivl-client-scripts:lua/registry.json (Com0g2 entries).
local function fulkeOfferOnTrigger(player, npc)
    return quest:sequence(
        quest:event('processEventFulkeStart'):actor(getStaticActor('Com0g2')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.grandCompany.twinAdder.WHY_DID_IT_HAVE_TO_BE_SNAKES) == false then
                return true
            end

            -- Acceptance inducts the recruit so the seal reward below is admissible.
            acceptingPlayer:inductGrandCompanyRecruit(bahamut.grandCompany.TWIN_ADDER)
            return completeForFulke(acceptingPlayer, npc, true)
        end))
end

local function fulkeRewardOnTrigger(player, npc)
    return completeForFulke(player, npc, false)
end

quest.offers =
{
    {
        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = fulkeOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0 or prog == 1
        end,

        [bahamut.zone.ADDERS_NEST] =
        {
            ['Serpent_Fulke'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = fulkeRewardOnTrigger,
            },
        },
    },
}

return quest
