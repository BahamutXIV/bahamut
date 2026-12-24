-----------------------------------
-- Quest: Waste Not Want Not
-- Quest ID: 110828
-- Quest Actor: Etc5g0
-- Wiki: https://bahamut.miraheze.org/wiki/Waste_Not_Want_Not
-- Seq 0: Carry Vkorolon's word to Pfarahr
-- Seq 1: Report back to Vkorolon
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.WASTE_NOT_WANT_NOT)

quest.flags =
{
    TalkedPfarahr = 0,
}

quest.rewards =
{
    ['completion:event'] = { exp = 200 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 2
end

-- Abandoning hands the errand back to Vkorolon and takes Pfarahr's marker.
quest.onAbandonQuest = function(player)
    local vkorolon = getWorldManager():getActorInWorldByUniqueId('Vkorolon')
    local pfarahr = getWorldManager():getActorInWorldByUniqueId('Pfarahr')
    if vkorolon ~= nil and quest.canAcceptQuest(player) then
        vkorolon:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if pfarahr ~= nil then
        pfarahr:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local function acceptFromVkorolon(player, npc)
    return quest:sequence(
        quest:event('processEventVKOROLONStart'):actor(getStaticActor('Etc5g0')):expect(1),
        quest:lambda(function(acceptingPlayer)
            if acceptingPlayer:addQuest(bahamut.quest.side.WASTE_NOT_WANT_NOT) == false then
                return true
            end

            npc:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.NONE)
            local pfarahr = getWorldManager():getActorInWorldByUniqueId('Pfarahr')
            if pfarahr ~= nil then
                pfarahr:setQuestGraphic(acceptingPlayer, bahamut.questGraphic.AVAILABLE)
            end

            return true
        end))
end

local advanceToReportBack = quest:transition(
    {
        milestone = 'phase:report',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

-- Message 25225 announces the journal update, and the turn-in marker has to go
-- up on Vkorolon while the player is still standing at Pfarahr.
local function deliverToPfarahr(player, npc)
    if advanceToReportBack(player) == 'applied' then
        local worldMaster = getWorldMaster()
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
        player:sendUserData('attention', worldMaster, '', bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        local vkorolon = getWorldManager():getActorInWorldByUniqueId('Vkorolon')
        if vkorolon ~= nil then
            vkorolon:setQuestGraphic(player, bahamut.questGraphic.COMPLETE)
        end
    end
end

local turnInToVkorolon = quest:turnIn(advanceToCompletion)

-- Vkorolon answers a higher-tier offer and higher-tier sections of another
-- quest, so this quest's declarations keep their declared tier instead of
-- taking the active tier the sections literal would otherwise give them.
quest.offers =
{
    {
        -- Above Prophecy Inspection's late-chain fallback at the same NPC.
        priority = bahamut.questPriority.DEFAULT,

        [bahamut.zone.GRIDANIA] =
        {
            ['Vkorolon'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromVkorolon,
            },
        },
    },
}

quest.sections =
{
    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Vkorolon'] = quest:progressEvent('processEvent_000_1'),
            ['Pfarahr'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = deliverToPfarahr,
            },
        },
    },

    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Vkorolon'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_020'),
            },

            ['Pfarahr'] = quest:progressEvent('processEvent_010_1'),

            onFinish =
            {
                ['processEvent_020'] = turnInToVkorolon,
            },
        },
    },
}

return quest
