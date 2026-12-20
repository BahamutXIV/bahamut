-----------------------------------
-- Quest: Ring of Deceit
-- Quest ID: 110848
-- Quest Actor: Etc5u0
-- Wiki: https://bahamut.miraheze.org/wiki/Ring_of_Deceit
-- Seq 0: Hear Judithe out about the ring
-- Seq 1: Report the deceit back to Otopa Pottopa
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.RING_OF_DECEIT)

quest.rewards =
{
    ['completion:event'] = { exp = 200 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        (player:hasCompletedQuest(bahamut.quest.mainScenario.TREASURES_OF_THE_MAIN) or
            player:hasCompletedQuest(bahamut.quest.mainScenario.SOULS_GONE_WILD) or
            player:hasCompletedQuest(bahamut.quest.mainScenario.COURT_IN_THE_SANDS))
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 1
end

quest.onAbandonQuest = function(player)
    local otopaPottopa = getWorldManager():getActorInWorldByUniqueId('Otopa_Pottopa')
    local judithe = getWorldManager():getActorInWorldByUniqueId('Judithe')

    if otopaPottopa ~= nil and quest.canAcceptQuest(player) then
        otopaPottopa:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if judithe ~= nil then
        judithe:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromOtopaPottopa = quest:acceptOffer('processEventOTOPAPOTTOPAStart', 'Etc5u0')

local hearJuditheOut = quest:transition(
    {
        milestone = 'handoff:event',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local function hearOutJudithe(player, npc)
    if hearJuditheOut(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToOtopaPottopa = quest:turnIn(advanceToCompletion)

quest.offers =
{
    -- Otopa Pottopa takes on a client whose ring went missing
    {
        priority = bahamut.questPriority.DEFAULT,

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromOtopaPottopa,
            },
        },
    },
}

-- Every action keeps the default tier: Court in the Sands shares these NPCs,
-- and the two quests are never journal-active together, so their sections
-- never match simultaneously for a shared NPC.
quest.sections =
{
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] = quest:progressEvent('processEvent_000_1'),

            ['Judithe'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = hearOutJudithe,
            },
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Otopa_Pottopa'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_020'),
            },

            ['Judithe'] = quest:progressEvent('processEvent_010_1'),

            onFinish =
            {
                ['processEvent_020'] = turnInToOtopaPottopa,
            },
        },
    },
}

return quest
