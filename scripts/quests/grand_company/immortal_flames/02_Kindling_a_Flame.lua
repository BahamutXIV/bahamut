-----------------------------------
-- Quest: Kindling a Flame
-- Quest ID: 111802
-- Quest Actor: Com0u2
-- Seq 0: Aubrey's seal reward, retrying until it fits
-- Seq 1: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME)

-- Completion pays and completes in one native transaction.
quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 111802).
    -- xivl-client-data:docs/grand-company-reward-rows.md (quest_new_reward row 111802).
    ['completion:event'] = { exp = 1100, seal_company = bahamut.grandCompany.IMMORTAL_FLAMES, seal_amount = 250 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES) and
        -- Acceptance inducts the recruit, which a member of another company cannot be.
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.IMMORTAL_FLAMES)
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
            { enpc = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, icon = bahamut.questIcon.PLATE },
        },

        markers = { bahamut.journalMarker.kindlingAFlame.AUBREY },
    },

    [1] = {},
}

local function completeForAubrey(player, npc, accepted)
    local questId = bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME
    -- A paid milestone only retries completion. Otherwise refuse before Final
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

    -- The transition follows Final's resume, so it records against a finished
    -- coroutine. The run and its progress are taken before the wait, so an
    -- abandon and re-add while Final is open cannot settle the new run.
    local owned = player:getQuest(questId)
    local progFrom = quest:getProg(player)
    quest:event('processEventAUBREYFinal'):actor(getStaticActor('Com0u2')):perform(player, npc)
    quest:transition(player,
        {
            milestone = 'completion:event',
            prog = { from = progFrom, to = 1 },
            journal = { phase = 1 },
            cause = 'coroutineComplete',
            complete = true,
        }, owned)

    return true
end

-- Event names: xivl-client-scripts:lua/registry.json (Com0u2 entries).
local function aubreyOfferOnTrigger(player, npc)
    return quest:sequence(
        quest:event('processEventAUBREYStart'):actor(getStaticActor('Com0u2')):expect(1),
        quest:lambda(function(acceptingPlayer)
            -- Acceptance inducts the recruit in the same transaction, so the
            -- seal reward below is admissible.
            if acceptingPlayer:addQuest(bahamut.quest.grandCompany.immortalFlames.KINDLING_A_FLAME,
                    { recruitCompany = bahamut.grandCompany.IMMORTAL_FLAMES }) == false then
                return true
            end

            return completeForAubrey(acceptingPlayer, npc, true)
        end))
end

local function aubreyRewardOnTrigger(player, npc)
    return completeForAubrey(player, npc, false)
end

quest.offers =
{
    {
        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = aubreyOfferOnTrigger,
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

        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = aubreyRewardOnTrigger,
            },
        },
    },
}

return quest
