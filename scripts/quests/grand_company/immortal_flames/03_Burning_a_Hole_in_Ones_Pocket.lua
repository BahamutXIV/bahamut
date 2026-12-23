-----------------------------------
-- Quest: Burning a Hole in One's Pocket
-- Quest ID: 111803
-- Quest Actor: Com0u3
-- Wiki: https://bahamut.miraheze.org/wiki/Burning_a_Hole_in_One%27s_Pocket
-- Seq 0: accepted, and settled in the same talk or on a retry talk
-- Seq 1: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.immortalFlames.BURNING_A_HOLE_IN_ONES_POCKET)

-- Completion pays and completes in one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 111803).
    -- xivl-client-data:docs/grand-company-reward-rows.md lists no quest_new_reward row for 111803, so it pays no seals.
    ['completion:event'] = { exp = 1100 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME) and
        -- A member of another company is not offered the Immortal Flames errand.
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.IMMORTAL_FLAMES)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

-- Event names: xivl-client-scripts:lua/registry.json (Com0u3 entries).
-- Answer 1 of the client's ask accepts. xivl-client-scripts:docs/job-grand-company-event-contracts.md (Com0u3 row).
local function settleForRahz(player, npc)
    local questId = bahamut.quest.grandCompany.immortalFlames.BURNING_A_HOLE_IN_ONES_POCKET
    -- A retry talk finds the quest already accepted, so only a fresh offer adds it.
    if not player:hasQuest(questId) and player:addQuest(questId) == false then
        return true
    end

    -- The transition follows Start's resume, so it records against a finished coroutine.
    local result = quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = quest:getProg(player), to = 1 },
            cause = 'coroutineComplete',
            complete = true,
        })
    -- The company shop's spawn refresh leaves an unmatched actor's icon alone, so a settled talk clears it here.
    -- A failed settlement keeps the quest, and the refresh restores its offer icon.
    if result == 'queued' or result == 'applied' or result == 'alreadyApplied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end

    return true
end

local function rahzOfferOnTrigger(player, npc)
    return quest:sequence(
        quest:event('processEventUSANZIStart'):actor(getStaticActor('Com0u3')):expect(1),
        quest:lambda(function(acceptingPlayer)
            return settleForRahz(acceptingPlayer, npc)
        end))
end

-- A section handler cannot end a declined confirm, so the retry reads the answer itself.
local function rahzRetryOnTrigger(player, npc)
    local outcome = quest:event('processEventUSANZIStart'):actor(getStaticActor('Com0u3')):expect(1):perform(player, npc)
    if outcome.kind == Action.Outcome.Started then
        settleForRahz(player, npc)
    end

    return true
end

quest.offers =
{
    {
        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Rahz'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = rahzOfferOnTrigger,
            },
        },
    },
}

-- An accepted quest whose settlement failed offers the same talk again.
quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Rahz'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = rahzRetryOnTrigger,
            },
        },
    },
}

return quest
