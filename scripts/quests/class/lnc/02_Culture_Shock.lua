-----------------------------------
-- Quest: Culture Shock
-- Quest ID: 110181
-- Quest Actor: Lnc300
-- Wiki: https://bahamut.miraheze.org/wiki/Culture_Shock
-- Seq 0: J'moldva sends the Wailer to canvass Gagaruna in Ul'dah
-- Seq 10: Dreues tests the Wailer in Ul'dah
-- Seq 20: J'moldva's caravan order
-- Seq 30: defend the Ul'dahn caravan in Central Shroud
-- Seq 40: the brazen-faced broker's thanks
-- Seq 50: report to J'moldva
-- Seq 60: Willelda's reward
-- Seq 70: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.class.lancer.CULTURE_SHOCK, 'Quest/QuestDirectorLnc30001')

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (row for client_quest_id 110181).
    -- 1.23b pays EXP and gil; guild marks are not part of this patch.
    ['completion:event'] = { exp = 3420, gil = 30000 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.class.lancer.A_WAILING_WELCOME)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 60
end

quest.contentAreas =
{
    caravan =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Lnc30001',
        content = 'SimpleContentLnc30001',
        contentZoneId = bahamut.zone.CENTRAL_SHROUD,
        from = 'currentArea',
    },
}

-- The caravan trigger, where the defense lands.
local caravanEntry = { x = 379.700, y = 6.188, z = -14.300, rot = 0.000 }

-- The broker's own spawn in the barracks, where the defense returns for his thanks.
local brokerPost = { x = 187.480, y = 27.500, z = -1583.960, rot = 0.000 }

local caravanTrigger = { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Lnc300_Caravan_Trigger' }

quest.phases =
{
    [0] =
    {
        enpcs = { { enpc = bahamut.enpcClass.GAGARUNA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.cultureShock.GAGARUNA },
    },

    [10] =
    {
        enpcs = { { enpc = bahamut.enpcClass.DREUES, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.cultureShock.DREUES },
    },

    [20] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.cultureShock.JMOLDVA },
    },

    [30] =
    {
        enpcs = { caravanTrigger },
        markers = { bahamut.journalMarker.cultureShock.OBJECTIVE },
    },

    [40] =
    {
        enpcs = { { enpc = bahamut.enpcClass.BRAZEN_FACED_BROKER, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.cultureShock.BRAZEN_FACED_BROKER },
    },

    [50] =
    {
        enpcs = { { enpc = bahamut.enpcClass.JMOLDVA, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.cultureShock.JMOLDVA2 },
    },

    [60] =
    {
        enpcs = { { enpc = bahamut.enpcClass.WILLELDA, icon = bahamut.questIcon.PLATE } },
        markers = { bahamut.journalMarker.cultureShock.WILLELDA },
    },
}

quest.onEventStarted = quest:dutyResume(
    {
        prog = 30,
        content = 'SimpleContentLnc30001',
        -- lnc30065 is the defense's aftermath; it fades in after the return warp.
        aftermathEvent = 'processEvent065',
        to = 40,
        milestone = 'caravan:defended',
        landing = brokerPost,
        zone = bahamut.zone.GRIDANIA_206,
    })

-- Event names: xivl-client-scripts:lua/registry.json (Lnc300 entries).
-- The opening scene asks nothing, so the offer is taken once it closes.
local function jmoldvaOfferOnTrigger(player, npc)
    return quest:sequence(
        quest:event('processEventJMoldvaStart'):actor(getStaticActor('Lnc300')),
        quest:lambda(function(acceptingPlayer)
            acceptingPlayer:addQuest(bahamut.quest.class.lancer.CULTURE_SHOCK)
            if acceptingPlayer:getQuest(bahamut.quest.class.lancer.CULTURE_SHOCK) == nil then
                return true
            end

            quest:advanceTo(acceptingPlayer, 0, 'quest:start')
            return true
        end))
end

-- A declined or lost defense keeps Prog 30, so the same push opens the next attempt.
local function caravanOnPush(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    quest:delegate(player, activeQuest, 'processEvent050')
    local answer = quest:delegate(player, activeQuest, 'contentsJoinAskInBasaClass')
    if answer == 1 then
        -- lnc30060 shows the Garlean flyover before the attack.
        quest:delegate(player, activeQuest, 'processEvent060')
    end

    player:endEvent()
    if answer == 1 and bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) then
        quest:enterContent(player, 'caravan', caravanEntry)
    end
end

local willeldaRewardOnTrigger = quest:completeAfterScene('processEvent075', 70)

quest.offers =
{
    {
        [bahamut.zone.GRIDANIA_206] =
        {
            ['Jmoldva'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = jmoldvaOfferOnTrigger,
            },
        },
    },
}

quest.sections =
{
    -- Gagaruna's Pugilist offers sit at the offer tier and his Pugilist steps at the active
    -- tier, so the canvass takes the active tier and waits while a Pugilist quest is held.
    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 0 and
                not player:hasQuest(bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES) and
                not player:hasQuest(bahamut.quest.class.pugilist.TWO_SIDES_TO_EVERY_CHIP)
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Gagaruna'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:sceneStep('processEvent020', 10, 'gagaruna:canvassed'),
            },
        },
    },

    {
        priority = bahamut.questPriority.ACTIVE,

        check = function(player, prog)
            return prog == 10
        end,

        [bahamut.zone.ULDAH] =
        {
            ['Dreues'] = { onTrigger = quest:sceneStep('processEvent030', 20, 'dreues:tested') },
        },
    },

    {
        check = function(player, prog)
            return prog == 20
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Jmoldva'] = { onTrigger = quest:sceneStep('processEvent040', 30, 'jmoldva:caravan') },
        },
    },

    {
        check = function(player, prog)
            return prog == 30
        end,

        [bahamut.zone.CENTRAL_SHROUD] =
        {
            ['Lnc300_Caravan_Trigger'] = { onPush = caravanOnPush },
        },
    },

    {
        check = function(player, prog)
            return prog == 40
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Lnc300_Brazen_Broker'] = { onTrigger = quest:sceneStep('processEvent068', 50, 'broker:thanked') },
        },
    },

    {
        check = function(player, prog)
            return prog == 50
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Jmoldva'] = { onTrigger = quest:sceneStep('processEvent070', 60, 'jmoldva:report') },
        },
    },

    {
        check = function(player, prog)
            return prog == 60 and quest:meetsLevelRequirement(player)
        end,

        [bahamut.zone.GRIDANIA_206] =
        {
            ['Willelda'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onTrigger = willeldaRewardOnTrigger,
            },
        },
    },
}

return quest
