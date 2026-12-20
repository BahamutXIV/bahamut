-----------------------------------
-- Quest: Mysteries of the Red Moon
-- Quest ID: 110840
-- Quest Actor: Etc5l2
-- Wiki: https://bahamut.miraheze.org/wiki/Mysteries_of_the_Red_Moon
-- Seq 0: Read the dossier Kopuru Fupuru left in the Quicksand
-- Seq 5: Report what the dossier says
-----------------------------------

---@type BahamutQuestEntity
local quest = Quest:new(bahamut.quest.side.MYSTERIES_OF_THE_RED_MOON)

-- The completion cutscene granted this reward directly; declaring it here
-- keeps the amount idempotent through the framework instead of the action.
quest.rewards =
{
    ['completion:event'] = { exp = 1120 },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.side.PRIVATE_EYES)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 5
end

-- The dossier key item the events show; no action in this file moves it.
quest.onAbandonQuest = function(player)
    local kopuruFupuru = getWorldManager():getActorInWorldByUniqueId('Kopuru_Fupuru')
    if kopuruFupuru ~= nil and quest.canAcceptQuest(player) then
        kopuruFupuru:setQuestGraphic(player, bahamut.questGraphic.AVAILABLE)
    end

    local book = getWorldManager():getActorInWorldByUniqueId('Book_Etc5l2')
    if book ~= nil then
        book:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

local acceptFromKopuruFupuru = quest:acceptOffer('processEventStart', 'Etc5l2')

local readTheDossier = quest:transition(
    {
        milestone = 'intro:event',
        prog = { to = 5 },
        journal = { phase = 5 },
    })

-- The read clears the marker on the book itself, so the action keeps the actor
-- the event ran on rather than looking it up again.
local function openTheDossier(player, npc)
    if readTheDossier(player) == 'applied' then
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- The memorandum is announced as an obtained item, not as a key item, so room is
-- checked here and the grant stays with its message.
local memorandumReward = { keyItems = { bahamut.item.UNSEALED_MEMORANDUM } }

local finishAtCutscene = quest:transition(
    {
        milestone = 'completion:event',
        prog = { to = 6 },
        journal = { phase = 6 },
    })

-- The Limsa cutscene push both reports the dossier's contents and turns the
-- quest in; retail has no separate report-then-turn-in action here.
local function reportAndTurnIn(player, npc)
    if bahamut.questReward.check(player, memorandumReward) ~= bahamut.invError.SUCCESS then
        return
    end

    if finishAtCutscene(player) == 'applied' then
        player:getItemPackage(bahamut.inventoryLocation.KEYITEMS):addItem(bahamut.item.UNSEALED_MEMORANDUM, 1, 1)
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM, bahamut.messageType.SYSTEM, bahamut.item.UNSEALED_MEMORANDUM, 1)
        player:completeQuest(bahamut.quest.side.MYSTERIES_OF_THE_RED_MOON)
        npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
    end
end

-- The inn exit offers an optional shortcut warp back to the Quicksand; it
-- carries no action of its own and answers at both SEQ_000 and SEQ_005.
local function exitToQuicksand(player, npc, activeQuest, eventName, cause, result)
    if result == 1 then
        getWorldManager():changeZone(player, nil, 0, 15, -104.296, 203.000, 162.257, -0.400, 209)
    end
end

quest.offers =
{
    {
        -- Kopuru Fupuru also offers Prophecy Inspection once this quest is done.
        priority = bahamut.questPriority.OFFER,

        [bahamut.zone.ULDAH_209] =
        {
            ['Kopuru_Fupuru'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = acceptFromKopuruFupuru,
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
            ['Book_Etc5l2'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEvent000'),
            },

            onFinish =
            {
                ['processEvent000'] = openTheDossier,
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.ULDAH_209] =
        {
            ['Book_Etc5l2'] = quest:progressEvent('processEvent000_BOOK'),
        },
    },

    {
        [bahamut.zone.ULDAH_209] =
        {
            -- Retail warps into zone 181 (Merchants Ward) here. Its
            -- zones.sql row is seeded name-only (zone_name NULL, no
            -- class_path), and the zone loader skips NULL zone_name rows,
            -- so the warp stays disabled until the row is completed.
            ['Kopuru_Fupuru'] = quest:progressEvent('processEvent000_KOPURU'),
        },
    },

    {
        check = function(player, prog)
            return prog == 0 or prog == 5
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Inn_Exit_Etc5l2'] =
            {
                onSpawnGraphic = bahamut.questGraphic.AVAILABLE,
                onTrigger = quest:progressEvent('processEventExit'),
                onFinish = { ['processEventExit'] = exitToQuicksand },
            },
        },
    },

    {
        check = function(player, prog)
            return prog == 5
        end,

        [bahamut.zone.LIMSA_LOMINSA] =
        {
            ['Cutscene_Push_Trigger_Etc5l2'] =
            {
                onSpawnGraphic = bahamut.questGraphic.COMPLETE,
                onPush = quest:progressEvent('processEvent005_NQ'),
                onFinish = { ['processEvent005_NQ'] = reportAndTurnIn },
            },
        },
    },
}

return quest
