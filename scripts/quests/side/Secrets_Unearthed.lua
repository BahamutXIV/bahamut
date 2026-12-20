-----------------------------------
-- Quest: Secrets Unearthed
-- Quest ID: 110755
-- Quest Actor: Wld0u3
-- Wiki: https://bahamut.miraheze.org/wiki/Secrets_Unearthed
-- Seq 0: Learn what the Mirage Trust is after from Abelard
-- Seq 1: Report back to Mumukiya
-----------------------------------

local quest = Quest:new(bahamut.quest.side.SECRETS_UNEARTHED)

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 960,
        items = { { itemId = bahamut.item.LEATHER_MITTS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

quest.phases =
{
    [0] = { markers = { bahamut.journalMarker.secretsUnearthed.ABELARD } },
    [1] = { markers = { bahamut.journalMarker.secretsUnearthed.MUMUKIYA } },
}

quest.onAbandonQuest = function(player)
    local mumukiya = getWorldManager():getActorInWorldByUniqueId('Mumukiya')
    if mumukiya ~= nil and quest.canAcceptQuest(player) then
        mumukiya:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    local abelard = getWorldManager():getActorInWorldByUniqueId('Abelard')
    if abelard ~= nil then
        abelard:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromMumukiya = quest:acceptOffer('processEventMUMUKIYAStart', 'Wld0u3')

local carryFindingsToMumukiya = quest:transition(
    {
        milestone = 'handoff:event',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local function hearAbelardOut(player, npc)
    if carryFindingsToMumukiya(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local finishAtMumukiya = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local turnInToMumukiya = quest:turnIn(finishAtMumukiya)

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Mumukiya'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromMumukiya,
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

        [bahamut.zone.ULDAH_209] =
        {
            ['Mumukiya'] = quest:progressEvent('processEvent_000'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Abelard'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = hearAbelardOut,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.CENTRAL_THANALAN] =
        {
            ['Abelard'] = quest:progressEvent('processEvent_010_1'),
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Mumukiya'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_020'),
            },

            onFinish =
            {
                ['processEvent_020'] = turnInToMumukiya,
            },
        },
    },
}

return quest
