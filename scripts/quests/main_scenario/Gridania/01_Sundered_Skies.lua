-----------------------------------
-- Quest: Sundered Skies
-- Quest ID: 110005
-- Quest Actor: Man0g0
-- Wiki: https://bahamut.miraheze.org/wiki/Sundered_Skies
-- Seq 0:  Yda and Papalymo
-- Seq 5:  Wolf Pack instance
-- Seq 10: Adventurers' Guild
-----------------------------------

local quest = Quest:new(bahamut.quest.mainScenario.SUNDERED_SKIES, 'Quest/QuestDirectorMan0g001')

quest.flags =
{
    OpeningTalkDone = 0,
    TalkedToPapalymo = 1,
    TalkedToTkebbe = 2,
    TargetTutorialStarted = 3,
}

quest.contentArea =
{
    path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
    actor = 'man0g01',
    content = 'SimpleContent30010',
}

-- Yda holds the objective until her first talk, then defers to Papalymo's
-- mini-tutorial; Papalymo's predicate is the mirror of hers.
local function isYdaMarked(player)
    return not quest:getFlag(player, 'OpeningTalkDone') or
        quest:getFlag(player, 'TalkedToPapalymo')
end

local function isPapalymoMarked(player)
    return quest:getFlag(player, 'OpeningTalkDone') and
        not quest:getFlag(player, 'TalkedToPapalymo')
end

quest.phases =
{
    [0] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.YDA,      icon = bahamut.questIcon.MAP, when = isYdaMarked,     push = function(player) return not quest:getFlag(player, 'OpeningTalkDone') end },
            { enpc = bahamut.enpcClass.PAPALYMO, icon = bahamut.questIcon.MAP, when = isPapalymoMarked },
        },

        markers =
        {
            { marker = bahamut.journalMarker.sunderedSkies.YDA,      when = isYdaMarked },
            { marker = bahamut.journalMarker.sunderedSkies.PAPALYMO, when = isPapalymoMarked },
        },
    },

    [10] =
    {
        enpcs =
        {
            bahamut.enpcClass.FARRIMOND,
            bahamut.enpcClass.CECILIA,
            bahamut.enpcClass.SWETHYNA,
            bahamut.enpcClass.LONSYGG,
            { enpc = bahamut.enpcClass.TKEBBE,         icon = bahamut.questIcon.MAP, when = function(player) return not quest:getFlag(player, 'TalkedToTkebbe') end },
            { enpc = bahamut.enpcClass.BLOCKER1,       talk = false,                 push = true },
            { enpc = bahamut.enpcClass.PUSH_ADV_GUILD, talk = false,                 push = true,                                                                   icon = bahamut.questIcon.HIDE },
        },

        markers = { bahamut.journalMarker.sunderedSkies.ADVENTURERS_GUILD },
    },
}

quest.openingTutorial =
{
    minimumHpLock = 1,
    magicEvent = 'processTtrBtlMagic001',
    battleEvent = 'processTtrBtl001',
    followupEvent = 'processTtrBtl002',
    finalEvent = 'processEvent020_1',
    attentionValue = 2,
    flow = 'grid',
    magicWaitInBranch = false,
    firstSpellMessage =
    {
        text = bahamut.questText.sunderedSkies.RIGHT_OFF_GO_THEN,
        sender = bahamut.displayName.YDA,
    },
    milestone = 'tutorial:complete',
    prog = { to = 10 },
    journal = { phase = 10 },
    onLeave = function(player)
        player:endEvent()
        player:getZone():contentFinished()
        getWorldManager():changeZone(player, 'PrivateAreaMasterPast', 1, 15, 175.380, -1.210, -1156.510, -2.100, bahamut.zone.GRIDANIA)
    end,
}

-- The wolf-pack instance starts its content group from the director's own
-- start hook; SimpleContent30010's onCreate deliberately leaves it alone.
quest.onCreateContentArea = function(players, director, contentArea, contentGroup)
    director:startContentGroup()
end

quest.main = function(director, contentGroup)
    quest.onCreateContentArea(director:getPlayerMembers(), director, director:getZone(), contentGroup)
end

local advanceToContent = quest:transition(
    {
        milestone = 'tutorial:content',
        prog = { to = 5 },
        journal = { phase = 5 },
    })

quest.nextQuest =
{
    currentQuestId = bahamut.quest.mainScenario.SUNDERED_SKIES,
    nextQuestId = bahamut.quest.mainScenario.SOULS_GONE_WILD,
    nextActor = 'Man0g1',
    nextStartEvent = 'processEvent100',
    nextQuestText = bahamut.questText.soulsGoneWild,
    warpIndex = 2,
    x = 67.034,
    y = 4.000,
    z = -1205.650,
    rot = -1.074,
    zone = bahamut.zone.GRIDANIA,
}

local beginNextQuest = quest:beginNextQuest(quest.nextQuest)

quest.sections =
{
    -- The target tutorial must play once before the talk tutorial opens: a
    -- second push replays nothing, and a talk before the push stays silent.
    {
        check = function(player, prog)
            return prog == 0 and not quest:getFlag(player, 'TargetTutorialStarted') and
                not quest:getFlag(player, 'OpeningTalkDone')
        end,

        [bahamut.zone.CENTRAL_SHROUD_166] =
        {
            ['Yda'] =
            {
                onPush = quest:progressEvent('processTtrNomal002'),
            },

            onFinish =
            {
                ['processTtrNomal002'] = quest:setFlagAction('TargetTutorialStarted'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, 'TargetTutorialStarted') and
                not quest:getFlag(player, 'OpeningTalkDone')
        end,

        [bahamut.zone.CENTRAL_SHROUD_166] =
        {
            ['Yda'] =
            {
                onTrigger = quest:progressEvent('processTtrNomal003'),
            },

            onFinish =
            {
                ['processTtrNomal003'] = quest:setFlagAction('OpeningTalkDone'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, 'OpeningTalkDone') and
                not quest:getFlag(player, 'TalkedToPapalymo')
        end,

        [bahamut.zone.CENTRAL_SHROUD_166] =
        {
            ['Yda'] = quest:progressEvent('processEvent000_3'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and quest:getFlag(player, 'OpeningTalkDone') and
                quest:getFlag(player, 'TalkedToPapalymo')
        end,

        [bahamut.zone.CENTRAL_SHROUD_166] =
        {
            ['Yda'] = quest:progressEvent('processEvent010_1'),

            onFinish =
            {
                ['processEvent010_1'] = function(player)
                    quest:clearQuestData(player)
                    player:endEvent()

                    if advanceToContent(player) == 'applied' then
                        quest:updateENpcs(player)

                        local contentArea = quest:createContentArea(player)
                        if contentArea == nil then
                            return
                        end

                        local director = contentArea:getContentDirector()
                        director:startDirector(false)
                        player:kickEvent(director, 'noticeEvent', true)
                        player:setLoginDirector(director)
                        player:changeState(0)
                        getWorldManager():changeZoneContent(player, contentArea, 362.409, 4.000, -703.817, 1.542, 16)
                    else
                        player:endEvent()
                    end
                end,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 0 and isPapalymoMarked(player)
        end,

        [bahamut.zone.CENTRAL_SHROUD_166] =
        {
            ['Papalymo'] = quest:progressEvent('processEvent000_2'),

            onFinish =
            {
                ['processEvent000_2'] = quest:setFlagAction('TalkedToPapalymo'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 10 and not quest:getFlag(player, 'TalkedToTkebbe')
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Tkebbe'] = quest:progressEvent('processEvent020_5'),

            onFinish =
            {
                ['processEvent020_5'] = quest:setFlagAction('TalkedToTkebbe'),
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA] =
        {
            -- The handoff plays processEvent100 on the Man0g1 actor it just
            -- granted, so this route must not open one on Man0g0 first. The
            -- guild entry is a proximity push; the talk form stays for a
            -- direct click on the door.
            ['Gridania_Opening_Exit'] =
            {
                onPush = beginNextQuest,
                onTrigger = beginNextQuest,
            },
        },
    },

    -- Adventurers' Guild flavor NPCs; none of them move prog.
    {
        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Farrimond'] = quest:progressEvent('processEvent020_4'),
            ['Cecilia'] = quest:progressEvent('processEvent020_3'),
            ['Swethyna'] = quest:progressEvent('processEvent020_2'),

            ['Gridania_Blocker1'] =
            {
                onPush = function(player)
                    callClientFunction(player, 'delegateEvent', player, getStaticActor('Man0g0'), 'processTtrBlkNml001')
                    getWorldManager():movePlayerInZone(player, 109.966, 7.559, -1206.117, -2.792)
                end,
            },
        },
    },

    -- Lonsygg's name collides with A Forbidden Love's active-tier route
    -- (unrelated storyline); this flavor line defers at the fallback tier
    -- to avoid it.
    {
        priority = bahamut.questPriority.FALLBACK,

        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.GRIDANIA] =
        {
            ['Lonsygg'] = quest:progressEvent('processEvent020_6'),
        },
    },
}

return quest
