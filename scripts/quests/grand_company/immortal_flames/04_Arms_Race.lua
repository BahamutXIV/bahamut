-----------------------------------
-- Quest: Arms Race
-- Quest ID: 111804
-- Quest Actor: Com0u4
-- Wiki: https://bahamut.miraheze.org/wiki/Arms_Race
-- Seq 0: accept Aubrey's orders
-- Seq 10: defeat three imperial waves near the Golden Bazaar
-- Seq 20: report to Aubrey
-- Seq 30: collect three arms contracts in the Ferry Docks instance
-- Seq 40: return the contracts to Aubrey
-- Seq 50: completed
-----------------------------------

local quest = Quest:new(bahamut.quest.grandCompany.immortalFlames.ARMS_RACE, 'Quest/SimpleQuestBattle/QuestDirectorCom0u401')

quest.settlement = 'native'

quest.rewards =
{
    -- xivl-captures:studies/elemen-quest-rewards-walkthroughs/derived/quest-exp-rewards.csv (111804).
    ['completion:event'] =
    {
        exp = 1760,
        consume =
        {
            { itemId = bahamut.item.WOOLVALE_ARMS_CONTRACT,         quantity = 1, package = bahamut.inventoryLocation.KEYITEMS },
            { itemId = bahamut.item.STRAIGHT_EDGE_TRADERS_CONTRACT, quantity = 1, package = bahamut.inventoryLocation.KEYITEMS },
            { itemId = bahamut.item.GIGAS_FORGE_CONTRACT,           quantity = 1, package = bahamut.inventoryLocation.KEYITEMS },
        },
    },
}

quest.canAcceptQuest = function(player)
    return quest:isUntaken(player) and
        quest:meetsLevelRequirement(player) and
        player:hasCompletedQuest(bahamut.quest.grandCompany.immortalFlames.BURNING_A_HOLE_IN_ONES_POCKET) and
        (player.gcCurrent == 0 or player.gcCurrent == bahamut.grandCompany.IMMORTAL_FLAMES)
end

quest.canCompleteQuest = function(player)
    return quest:getProg(player) == 50
end

quest.contentAreas =
{
    field =
    {
        path = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        actor = 'Com0u401',
        content = 'SimpleContentCom0u401',
        contentZoneId = bahamut.zone.EASTERN_THANALAN,
        from = 'currentArea',
        -- The field battle admits its owner and two helpers.
        maxPartySize = 3,
    },
}

-- A server copy, no tracked evidence names the retail docks instance.
local docksPrivateAreaType = 9
-- The entry trigger's post, also the return point facing back into the ferry building.
local docksPost = { x = -800.288, y = 8.000, z = 237.843, rot = 1.605 }
local docksLanding = { x = -833.241, y = 6.000, z = 250.088, rot = 0.607 }
local contracts =
{
    { uniqueId = 'Gc_1001633', itemId = bahamut.item.WOOLVALE_ARMS_CONTRACT,         event = 'processEvent_020', repeatEvent = 'processEvent_020_1' },
    { uniqueId = 'Gc_1001631', itemId = bahamut.item.STRAIGHT_EDGE_TRADERS_CONTRACT, event = 'processEvent_030', repeatEvent = 'processEvent_030_1' },
    { uniqueId = 'Gc_1001632', itemId = bahamut.item.GIGAS_FORGE_CONTRACT,           event = 'processEvent_040', repeatEvent = 'processEvent_040_1' },
}

local function hasContracts(player)
    for _, contract in ipairs(contracts) do
        if not bahamut.questItems.has(player, contract.itemId) then
            return false
        end
    end

    return true
end

local function missingContract(player)
    return not hasContracts(player)
end

-- Progression and marker bindings reconstruct the field duty and its item handoffs.
quest.phases =
{
    [0] =
    {
        enpcs =
        {
            -- The push circle is the class's shared radius 6 (calibration, not retail).
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0u4_Battle_Entry' },
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },
        markers = { bahamut.journalMarker.armsRace.BATTLE_ENTRY },
    },
    [1] =
    {
        -- Retail shows Aubrey's talk '!' after the duty (OxWLJFjNA60 5:29).
        enpcs = { { enpc = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, icon = bahamut.questIcon.MAP } },
        markers = { bahamut.journalMarker.armsRace.AUBREY },
    },
    [2] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER, icon = bahamut.questIcon.HIDE, talk = false, push = true, uniqueId = 'Com0u4_Docks_Entry' },
            {
                enpc = bahamut.enpcClass.BAMPONCET,
                icon = bahamut.questIcon.MAP,
                when = function(player)
                    return not bahamut.questItems.has(player, bahamut.item.WOOLVALE_ARMS_CONTRACT)
                end,
            },
            {
                enpc = bahamut.enpcClass.RAAKA_MAAKA,
                icon = bahamut.questIcon.MAP,
                when = function(player)
                    return not bahamut.questItems.has(player, bahamut.item.STRAIGHT_EDGE_TRADERS_CONTRACT)
                end,
            },
            {
                enpc = bahamut.enpcClass.C_NDANYA,
                icon = bahamut.questIcon.MAP,
                when = function(player)
                    return not bahamut.questItems.has(player, bahamut.item.GIGAS_FORGE_CONTRACT)
                end,
            },
            bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY,
        },
        markers =
        {
            {
                marker = bahamut.journalMarker.armsRace.WOOLVALE_ARMS,
                when = function(player)
                    return not bahamut.questItems.has(player, bahamut.item.WOOLVALE_ARMS_CONTRACT)
                end,
            },
            {
                marker = bahamut.journalMarker.armsRace.STRAIGHT_EDGE_TRADERS,
                when = function(player)
                    return not bahamut.questItems.has(player, bahamut.item.STRAIGHT_EDGE_TRADERS_CONTRACT)
                end,
            },
            {
                marker = bahamut.journalMarker.armsRace.GIGAS_FORGE,
                when = function(player)
                    return not bahamut.questItems.has(player, bahamut.item.GIGAS_FORGE_CONTRACT)
                end,
            },
        },
    },
    [3] =
    {
        enpcs =
        {
            { enpc = bahamut.enpcClass.FLAME_LIEUTENANT_AUBREY, icon = bahamut.questIcon.PLATE },
            -- Re-armed only to replace a lost contract, so the return arrival cannot fire it.
            {
                enpc = bahamut.enpcClass.OBJECTIVE_TRIGGER,
                icon = bahamut.questIcon.HIDE,
                talk = false,
                push = missingContract,
                when = missingContract,
                uniqueId = 'Com0u4_Docks_Entry',
            },
            bahamut.enpcClass.BAMPONCET,
            bahamut.enpcClass.RAAKA_MAAKA,
            bahamut.enpcClass.C_NDANYA,
        },
        markers = { bahamut.journalMarker.armsRace.AUBREY },
    },
    [4] = {},
}

quest.onEventStarted = quest:eventStartedAtProg(10)

quest.getJournalInformation = function(player)
    local result = {}
    for _, contract in ipairs(contracts) do
        result[#result + 1] = bahamut.questItems.has(player, contract.itemId) and 1 or 0
    end

    result[4] = 0
    result[5] = 0
    return unpack(result, 1, 5)
end

-- Event names: xivl-client-scripts:lua/registry.json (Com0u4).
-- Start answer 1: xivl-client-scripts:docs/job-grand-company-event-contracts.md (Com0u4 Start).
local function aubreyStartOnTrigger(player, npc, activeQuest)
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest or getStaticActor('Com0u4'), 'processEventAUBREYStart')
    player:endEvent()
    if answer ~= 1 then
        return true
    end

    if activeQuest == nil then
        if not quest.canAcceptQuest(player) then
            return true
        end

        player:addQuest(quest.questId)
        activeQuest = player:getQuest(quest.questId)
    end

    -- The native client journal uses phases 0..3 for server steps 10..40.
    -- xivl-client-scripts:docs/gc-quest-recoverability.md bounds recovered presentation, not server progression.
    quest:advanceOwned(player, activeQuest, 0, 10, 0, 'orders:accepted')
    return true
end

-- Calibration, not retail: the retail refusal text is unidentified.
local entrantRefusals =
{
    partyTooLarge = 'Your party is too large to enter this duty together.',
    memberNotReady = 'A party member is not ready to enter this duty.',
}

local function fieldOnPush(player, npc, activeQuest)
    local pos = player:getPos()
    if player:isDead() or player:getPrivateArea() ~= nil or
        (pos[0] - bahamut.companyFieldPosts.armsRace.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.armsRace.z) ^ 2 > 14 ^ 2 then
        player:endEvent()
        return
    end

    -- The party is checked before the prompt so a refusal costs no answer.
    local entrants, refusal = quest:getContentEntrants(player, 'field')
    if entrants == nil then
        player:sendMessage(bahamut.messageType.SYSTEM, '',
            entrantRefusals[refusal] or entrantRefusals.memberNotReady)
        player:endEvent()
        return
    end

    -- The common ScenarioBaseClass join prompt also serves field entries.
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'contentsJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, 10) then
        return
    end

    quest:enterContent(player, 'field', bahamut.companyFieldPosts.armsRace, entrants)
end

local function docksOnPush(player, npc, activeQuest)
    local prog = quest:getProg(player)
    local pos = player:getPos()
    if player:isDead() or player:getPrivateArea() ~= nil or
        (pos[0] - docksPost.x) ^ 2 + (pos[2] - docksPost.z) ^ 2 > 14 ^ 2 or
        not (prog == 30 or (prog == 40 and not hasContracts(player))) then
        player:endEvent()
        return
    end

    -- The inherited QuestBaseClass prompt asks 'Enter this instance?' (worldMaster 34112, OxWLJFjNA60 9:33).
    local answer = callClientFunction(player, 'delegateEvent', player, activeQuest, 'instanceAreaJoinAskInBasaClass')
    player:endEvent()
    if answer ~= 1 or not bahamut.quest.isSameRun(quest, player, activeQuest, prog) then
        return
    end

    getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', docksPrivateAreaType,
        docksLanding.x, docksLanding.y, docksLanding.z, docksLanding.rot)
end

local function aubreyReportOnTrigger(player, npc, activeQuest)
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_010')
    player:endEvent()
    quest:advanceOwned(player, activeQuest, 20, 30, 2, 'battle:reported')
end

local function contractOnTrigger(player, npc, activeQuest)
    local progFrom = quest:getProg(player)
    for _, contract in ipairs(contracts) do
        if npc.actorName == contract.uniqueId then
            local held = bahamut.questItems.has(player, contract.itemId)
            callClientFunction(player, 'delegateEvent', player, activeQuest, held and contract.repeatEvent or contract.event)
            player:endEvent()
            if not bahamut.quest.isSameRun(quest, player, activeQuest, progFrom) or
                not bahamut.questItems.giveKeyItem(player, contract.itemId) then
                return
            end

            if progFrom == 30 and hasContracts(player) then
                -- The native toast waits for Prog 50, but retail shows it before the return load
                -- (OxWLJFjNA60 10:36-10:39).
                if quest:advanceOwned(player, activeQuest, 30, 40, 3, 'contracts:collected') then
                    attentionMessage(player, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, quest.questId)
                end
            else
                bahamut.quest.refreshENpcs(activeQuest)
            end

            if hasContracts(player) and player:getPrivateArea() ~= nil then
                getWorldManager():warpToPublicArea(player, docksPost.x, docksPost.y, docksPost.z, docksPost.rot)
            end

            return
        end
    end
end

local function aubreyClearOnTrigger(player, npc, activeQuest)
    if not hasContracts(player) then
        -- The contract NPCs remain available at Prog 40 to replace a missing item.
        player:endEvent()
        return
    end

    -- Argument 0 selects com0u410 before the final VOID reply.
    -- xivl-client-scripts:data/quest_contracts.json (Com0u4.processEvent_050).
    callClientFunction(player, 'delegateEvent', player, activeQuest, 'processEvent_050', 0)
    if bahamut.quest.isSameRun(quest, player, activeQuest, 40) and hasContracts(player) then
        local result = quest:transition(player,
            {
                milestone = 'completion:event',
                prog = { from = 40, to = 50 },
                journal = { phase = 4 },
                cause = 'coroutineComplete',
                complete = true,
            }, activeQuest)
        -- A settled talk clears the report mark; a failed settlement keeps the quest and its mark.
        if result == 'queued' or result == 'applied' or result == 'alreadyApplied' then
            npc:setQuestGraphic(player, bahamut.questGraphic.NONE)
        end
    end

    player:endEvent()
end

-- Retail arbitration between Aubrey's offers is unknown. The orders outrank It Kills
-- with Fire's default-tier offer, so the two offers never tie.
quest.offers =
{
    {
        priority = bahamut.questPriority.OFFER,
        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] = { onSpawnGraphic = bahamut.questGraphic.AVAILABLE, onTrigger = aubreyStartOnTrigger },
        },
    },
}

quest.sections =
{
    {
        check = function(player, prog)
            return prog == 0
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = { onTrigger = aubreyStartOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 10
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = quest:progressEvent('processEvent_000') },
        [bahamut.zone.EASTERN_THANALAN] = { ['Com0u4_Battle_Entry'] = { onPush = fieldOnPush } },
    },
    {
        check = function(player, prog)
            return prog == 20
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = { onTrigger = aubreyReportOnTrigger } },
    },
    {
        check = function(player, prog)
            return prog == 30
        end,
        [bahamut.zone.HALL_OF_FLAMES] = { ['Flame_Aubrey'] = quest:progressEvent('processEvent_010_1') },
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Com0u4_Docks_Entry'] = { onPush = docksOnPush },
            ['Gc_1001633'] = { onTrigger = contractOnTrigger },
            ['Gc_1001631'] = { onTrigger = contractOnTrigger },
            ['Gc_1001632'] = { onTrigger = contractOnTrigger },
        },
    },
    {
        check = function(player, prog)
            return prog == 40
        end,
        [bahamut.zone.HALL_OF_FLAMES] =
        {
            ['Flame_Aubrey'] = { onSpawnGraphic = bahamut.questGraphic.COMPLETE, onTrigger = aubreyClearOnTrigger },
        },
        [bahamut.zone.LIMSA_LOMINSA_230] =
        {
            ['Com0u4_Docks_Entry'] = { onPush = docksOnPush },
            ['Gc_1001633'] = { onTrigger = contractOnTrigger },
            ['Gc_1001631'] = { onTrigger = contractOnTrigger },
            ['Gc_1001632'] = { onTrigger = contractOnTrigger },
        },
    },
}

return quest
