-----------------------------------
-- Quest: The Ink Thief
-- Quest ID: 110838
-- Quest Actor: Etc5l0
-- Wiki: https://bahamut.miraheze.org/wiki/The_Ink_Thief
-- Seq 0: Collect the inkwell from Sweetnix
-- Seq 1: Carry the inkwell back to Mytesyn
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.THE_INK_THIEF)

quest.rewards =
{
    ['phase:item'] = { items = { { itemId = bahamut.item.INKWELL } } },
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

-- The spawn row names her in full; town scripts also answer to the short form.
quest.npcAliases = { Sweetnix = { 'Sweetnix', 'Sweetnix_Rosycheeks' } }

quest.onAbandonQuest = function(player)
    local mytesyn = getWorldManager():getActorInWorldByUniqueId('Mytesyn')
    local sweetnix = getWorldManager():getActorInWorldByUniqueId('Sweetnix_Rosycheeks')

    if mytesyn ~= nil and quest.canAcceptQuest(player) then
        mytesyn:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    if sweetnix ~= nil then
        sweetnix:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromMytesyn = quest:acceptOffer('processEventMYTESYNStart', 'Etc5l0')

local handOverInkwell = quest:transition(
    {
        milestone = 'phase:item',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local function receiveInkwell(player, npc)
    if handOverInkwell(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToMytesyn = quest:turnIn(advanceToCompletion)

quest.offers =
{
    {
        priority = bahamut.questPriority.DEFAULT,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Mytesyn'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromMytesyn,
            },
        },
    },
}

-- Sweetnix answers from either Limsa town area, and Mytesyn shares his own actions
-- with another investigation, so every section keeps the default tier.
quest.sections =
{
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Mytesyn'] = quest:progressEvent('processEvent_000_1'),

            ['Sweetnix'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = receiveInkwell,
            },
        },

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Sweetnix'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent_010'),
            },

            onFinish =
            {
                ['processEvent_010'] = receiveInkwell,
            },
        },
    },

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Mytesyn'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent_020'),
            },

            ['Sweetnix'] = quest:progressEvent('processEvent_010_1'),

            onFinish =
            {
                ['processEvent_020'] = turnInToMytesyn,
            },
        },

        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Sweetnix'] = quest:progressEvent('processEvent_010_1'),
        },
    },
}

return quest
