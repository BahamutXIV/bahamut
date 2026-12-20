-----------------------------------
-- Quest: Monster of Maw Most Massive
-- Quest ID: 110734
-- Quest Actor: Etc3u9
-- Wiki: https://bahamut.miraheze.org/wiki/Monster_of_Maw_Most_Massive
-- Seq 0: Put down the musk roselings
-- Seq 1: Report back to Dural Tharal
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.MONSTER_OF_MAW_MOST_MASSIVE)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 5340,
        gil = 8000,
        items = { { itemId = bahamut.item.MAGICKED_PRISM_MYTHRIL_EYE, quantity = 20 } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

local roselingsWanted = 8

quest.onAbandonQuest = function(player)
    local duralTharal = getWorldManager():getActorInWorldByUniqueId('Dural_Tharal')
    if duralTharal ~= nil and quest.canAcceptQuest(player) then
        duralTharal:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

-- The counter tops out one kill early: the last roseling is the transition
-- itself, which writes the full count into the journal.
quest.onKillBNpc = function(player, activeQuest, bnpcClassId)
    if quest:getProg(player) == 0 and bnpcClassId == bahamut.bnpcClass.MUSK_ROSELING then
        local nextCount = activeQuest:getCounter(0) + 1
        if nextCount >= roselingsWanted then
            return quest:transition(player,
                {
                    milestone = 'objectives:complete',
                    prog = { from = 0, to = 1 },
                    journal =
                    {
                        phase = 1,
                        counters = { [0] = roselingsWanted },
                    },
                    cause = 'immediate',
                })
        end

        activeQuest:incrementCounter(0, 1)
    end
end

local acceptFromDuralTharal = quest:acceptOffer('processEventStart', 'Etc3u9', 0, roselingsWanted)

-- Dural Tharal's standing line carries the kill tally on the static quest
-- actor, so this action stays hand-written rather than a progressEvent.
local function askDuralTharalAgain()
    return quest:event('processEventFree', 0, roselingsWanted):actor(getStaticActor('Etc3u9'))
end

local finishQuest = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToDuralTharal = quest:turnIn(finishQuest)

quest.offers =
{
    {
        [bahamut.zone.ULDAH] =
        {
            ['Dural_Tharal'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromDuralTharal,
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

        [bahamut.zone.ULDAH] =
        {
            ['Dural_Tharal'] = { onTrigger = askDuralTharalAgain },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Dural_Tharal'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEventClear'),
            },

            onFinish =
            {
                ['processEventClear'] = turnInToDuralTharal,
            },
        },
    },
}

return quest
