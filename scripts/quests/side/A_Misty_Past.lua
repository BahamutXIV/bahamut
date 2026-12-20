-----------------------------------
-- Quest: A Misty Past
-- Quest ID: 110646
-- Quest Actor: Etc2l3
-- Wiki: https://bahamut.miraheze.org/wiki/A_Misty_Past
-- Seq 0: Search the misty marker in Eastern La Noscea
-- Seq 1: Carry the ring back to Fongho
-- Seq 2: Hear Fongho's story out
-- Seq 3: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.A_MISTY_PAST)

quest.rewards =
{
    ['phase:item'] = { items = { { itemId = bahamut.item.MISTBEARD_INSIGNIA_RING } } },
    ['completion:event'] = { exp = 841 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 2
end

-- Abandoning hands the errand back to Fongho and takes the marker off the
-- search site, which only carries one while the search is running.
quest.onAbandonQuest = function(player)
    local fongho = getWorldManager():getActorInWorldByUniqueId('Fongho')
    local mistyMarker = getWorldManager():getActorInWorldByUniqueId('Misty_Marker_Etc2l3')
    if fongho ~= nil and quest.canAcceptQuest(player) then
        fongho:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if mistyMarker ~= nil then
        mistyMarker:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local advanceToFongho = quest:transition(
    {
        milestone = 'phase:item',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToTurnIn = quest:transition(
    {
        milestone = 'event:processEvent_015',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 3 },
        journal = { phase = 3 },
    })

local acceptFromFongho = quest:acceptOffer('processEventFONGHOStart', 'Etc2l3')

-- A full bag refuses the search with its marker kept, so the ring is never lost.
local function searchMistyMarker(player, npc)
    if advanceToFongho(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToFongho = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Fongho'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromFongho,
            },
        },
    },
}

quest.sections =
{
    -- Search the misty marker; Fongho only repeats himself
    {
        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Fongho'] = quest:progressEvent('processEvent_000'),
        },

        [bahamut.zone.EASTERN_LA_NOSCEA] =
        {
            ['Misty_Marker_Etc2l3'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = searchMistyMarker,
            },
        },

        [bahamut.zone.EASTERN_LA_NOSCEA_205] =
        {
            ['Misty_Marker_Etc2l3'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = searchMistyMarker,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Fongho'] = quest:progressEvent('processEvent_015'),

            onFinish =
            {
                ['processEvent_015'] = advanceToTurnIn,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 2
        end,

        [bahamut.zone.LOWER_LA_NOSCEA] =
        {
            ['Fongho'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_020'),
            },

            onFinish =
            {
                ['processEvent_020'] = turnInToFongho,
            },
        },
    },
}

return quest
