-----------------------------------
-- Quest: A Call to Arms
-- Quest ID: 110695
-- Quest Actor: Etc3u0
-- Wiki: https://bahamut.miraheze.org/wiki/A_Call_to_Arms
-- Seq 0: Sound out the five recruits for Fruhybolg
-- Seq 1: Report back to Fruhybolg
-- Seq 2: Turned in
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.A_CALL_TO_ARMS)

quest.flags =
{
    TalkedVannes = 0,
    TalkedJeger = 1,
    TalkedLettice = 2,
    TalkedZoengterbin = 3,
    TalkedThimm = 4,
}

quest.rewards =
{
    ['completion:event'] =
    {
        exp = 200,
        items = { { itemId = bahamut.item.SHEEPSKIN_LEGGINGS } },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) >= 1
end

-- The recruits Fruhybolg names, in journal order; the objective is done once
-- every one of them has been sounded out.
local recruitFlags =
{
    'TalkedVannes',
    'TalkedJeger',
    'TalkedLettice',
    'TalkedZoengterbin',
    'TalkedThimm',
}

quest.onAbandonQuest = function(player)
    local fruhybolg = getWorldManager():getActorInWorldByUniqueId('Fruhybolg')
    if fruhybolg ~= nil and quest.canAcceptQuest(player) then
        fruhybolg:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end
end

local function hasAllRecruitsTalked(player)
    for _, flag in ipairs(recruitFlags) do
        if not quest:getFlag(player, flag) then
            return false
        end
    end

    return true
end

local completeRecruitment = quest:transition(
    {
        milestone = 'recruits:complete',
        prog = { to = 1 },
        journal = { phase = 1 },
    })

local advanceToCompletion = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 2 },
        journal = { phase = 2 },
    })

local acceptFromFruhybolg = quest:acceptOffer('processEventFhruybolgStart', 'Etc3u0')

-- The section that routed here matched on the recruit still being unheard, so
-- the action records the answer and only then asks whether the last one is in.
local function recordRecruit(flag)
    return function(player, npc)
        quest:setFlag(player, flag, true)
        if hasAllRecruitsTalked(player) then
            completeRecruitment(player)
        end

        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local turnInToFruhybolg = quest:turnIn(advanceToCompletion)

-- Every recruit answers the same two actions, so the sections literal states them
-- per recruit rather than repeating the shape ten times.
local function recruitPending(npcName, flag, speakEvent)
    return
    {
        check = function(player, prog)
            return prog == 0 and not quest:getFlag(player, flag)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            [npcName] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent(speakEvent),
            },

            onFinish =
            {
                [speakEvent] = recordRecruit(flag),
            },
        },
    }
end

local function recruitAnswered(npcName, flag, afterEvent)
    return
    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, flag)
        end,

        [bahamut.zone.ULDAH_209] =
        {
            [npcName] = quest:progressEvent(afterEvent),
        },
    }
end

quest.offers =
{
    {
        [bahamut.zone.ULDAH_209] =
        {
            ['Fruhybolg'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromFruhybolg,
            },
        },
    },
}

quest.sections =
{
    -- Fruhybolg also answers a higher section elsewhere, so this keeps default
    -- priority rather than the active tier the literal would otherwise apply.
    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 0
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Fruhybolg'] = quest:progressEvent('processEvent000'),
        },
    },

    recruitPending('Vannes', 'TalkedVannes', 'processEvent005_V'),
    recruitAnswered('Vannes', 'TalkedVannes', 'processEvent005_V_2'),

    recruitPending('Jeger', 'TalkedJeger', 'processEvent005_J'),
    recruitAnswered('Jeger', 'TalkedJeger', 'processEvent005_J_2'),

    recruitPending('Lettice', 'TalkedLettice', 'processEvent005_L'),
    recruitAnswered('Lettice', 'TalkedLettice', 'processEvent005_L_2'),

    recruitPending('Zoengterbin', 'TalkedZoengterbin', 'processEvent005_Z'),
    recruitAnswered('Zoengterbin', 'TalkedZoengterbin', 'processEvent005_Z_2'),

    recruitPending('Thimm', 'TalkedThimm', 'processEvent005_T'),
    recruitAnswered('Thimm', 'TalkedThimm', 'processEvent005_T_2'),

    {
        priority = bahamut.questPriority.DEFAULT,

        check = function(player, prog)
            return prog == 1
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Fruhybolg'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = quest:progressEvent('processEvent010'),
            },

            onFinish =
            {
                ['processEvent010'] = turnInToFruhybolg,
            },
        },
    },
}

return quest
