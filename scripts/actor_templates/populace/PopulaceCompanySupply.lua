-----------------------------------
-- Template: Populace Company Supply
-----------------------------------

local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

local gcRep =
{
    [bahamut.enpcClass.STORM_LIEUTENANT_TAQA] = bahamut.grandCompany.MAELSTROM,
    [bahamut.enpcClass.SERPENT_LIEUTENANT_HELBMOENSYN] = bahamut.grandCompany.TWIN_ADDER,
    [bahamut.enpcClass.FLAME_COMMANDER_BOMPTOND] = bahamut.grandCompany.IMMORTAL_FLAMES,
}

local gcItems =
{ -- Static item list with seal value and maximum turn-in
    [111] = { id = bahamut.item.COBALT_INGOT, seals = 8, cap = 1900 },
    [112] = { id = bahamut.item.VELVETEEN_ROBE, seals = 68, cap = 300 },
    [113] = { id = bahamut.item.SMOKED_RAPTOR, seals = 3, cap = 5000 },
    [114] = { id = bahamut.item.STEEL_BARBUT, seals = 89, cap = 400 },

    [115] = { id = bahamut.item.RAW_SUNSTONE, seals = 5, cap = 3000 },
    [116] = { id = bahamut.item.YEW_BRANCH, seals = 3, cap = 5000 },
    [117] = { id = bahamut.item.YOUNG_NORTHERN_PIKE, seals = 5, cap = 3000 },
    [118] = { id = bahamut.item.JADE, seals = 9, cap = 3400 },

    [121] = { id = bahamut.item.OAK_LUMBER, seals = 5, cap = 3000 },
    [122] = { id = bahamut.item.LUNG_DROPS, seals = 5, cap = 2500 },
    [123] = { id = bahamut.item.LINEN_ROBE, seals = 92, cap = 200 },
    [124] = { id = bahamut.item.TOADSKIN_JACKET, seals = 99, cap = 400 },

    [125] = { id = bahamut.item.ELECTRUM_ORE, seals = 3, cap = 5000 },
    [126] = { id = bahamut.item.WALNUT_LOG, seals = 5, cap = 3000 },
    [127] = { id = bahamut.item.ASH_TUNA, seals = 3, cap = 5000 },
    [128] = { id = bahamut.item.BLACK_SOLE, seals = 3, cap = 6000 },

    [131] = { id = bahamut.item.COBALT_KATZBALGER, seals = 69, cap = 300 },
    [132] = { id = bahamut.item.SPHENE, seals = 9, cap = 1700 },
    [133] = { id = bahamut.item.GROWTH_FORMULA_GAMMA, seals = 6, cap = 3000 },
    [134] = { id = 1, seals = 1, cap = 1 }, -- Unknown

    [135] = { id = bahamut.item.RAW_AQUAMARINE, seals = 9, cap = 1700 },
    [136] = { id = bahamut.item.WALNUT_LOG, seals = 5, cap = 3000 },
    [137] = { id = bahamut.item.SABER_SARDINE, seals = 5, cap = 3000 },
    [138] = { id = bahamut.item.MANDRAKE, seals = 6, cap = 6000 },

    [211] = { id = bahamut.item.IRON_INGOT, seals = 5, cap = 3000 },
    [212] = { id = bahamut.item.LEATHER_TARGE, seals = 51, cap = 300 },
    [213] = { id = bahamut.item.EEL_PIE, seals = 2, cap = 3000 },
    [214] = { id = bahamut.item.COBALT_PLATED_JACKBOOTS, seals = 42, cap = 800 },

    [215] = { id = bahamut.item.RAW_SPHENE, seals = 5, cap = 3000 },
    [216] = { id = bahamut.item.IRON_INGOT, seals = 3, cap = 5000 },
    [217] = { id = bahamut.item.CRIMSON_CRAYFISH, seals = 2, cap = 3000 },
    [218] = { id = bahamut.item.VELODYNA_CARP, seals = 3, cap = 6000 },

}


local gcWeek =
{ -- Weekly item lists: [week][city][category]
    [1] =
    {
        [1] =
        {     -- Limsa
            [1] =
            { -- Supply
                gcItems[111],
                gcItems[112],
                gcItems[113],
                gcItems[114],
            },
            [2] =
            { -- Provision
                gcItems[115],
                gcItems[116],
                gcItems[117],
                gcItems[118],
            },
        },
        [2] =
        {     -- Gridania
            [1] =
            { -- Supply
                gcItems[121],
                gcItems[122],
                gcItems[123],
                gcItems[124],
            },
            [2] =
            { -- Provision
                gcItems[125],
                gcItems[126],
                gcItems[127],
                gcItems[128],
            },
        },
        [3] =
        {     -- Ul'dah
            [1] =
            { -- Supply
                gcItems[131],
                gcItems[132],
                gcItems[133],
                gcItems[134],
            },
            [2] =
            { -- Provision
                gcItems[135],
                gcItems[136],
                gcItems[137],
                gcItems[138],
            },
        },
    },

    [2] =
    {
        [1] =
        {     -- Limsa
            [1] =
            { -- Supply
                gcItems[211],
                gcItems[212],
                gcItems[213],
                gcItems[214],
            },
            [2] =
            { -- Provision
                gcItems[215],
                gcItems[216],
                gcItems[217],
                gcItems[218],
            },
        },
    },

}

-- Fourth-item status by city: { Supply, Provision }.
local gcDelivery =
{
    week = 1,
    bonus = { { 1, 1 }, { 0, 1 }, { 0, 1 } },
}

local _supplyQuest
local function supplyQuest()
    _supplyQuest = _supplyQuest or getStaticActor('Noc001')
    return _supplyQuest
end




entity.onEventStarted = function(player, npc, triggerName)
    local playerGC = player.gcCurrent
    local limsaRank = player.gcRankLimsa
    local gridaniaRank = player.gcRankGridania
    local uldahRank = player.gcRankUldah

    local npcId = npc:getActorClassId()
    local npcGC = gcRep[npcId]

    if playerGC ~= npcGC then
        if playerGC == 0 then
            callClientFunction(player, 'eventTalkPreJoin')
        else
            callClientFunction(player, 'eventTalkExclusive')
        end
    else
        callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'pENPCAskSupplyWelcome', gcRep[npcId])
        while true do
            local choice = callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'pENPCAskSupply', gcRep[npcId])

            if choice == 2 then     -- Supply
                entity.deliveryMenuInfo(player, npcGC, 1)
            elseif choice == 3 then -- Provision
                entity.deliveryMenuInfo(player, npcGC, 2)
            elseif choice == 4 then -- Expeditionary
                local proceed = false

                if (playerGC == bahamut.grandCompany.MAELSTROM and limsaRank >= 13 and limsaRank <= 111)
                    or (playerGC == bahamut.grandCompany.TWIN_ADDER and gridaniaRank >= 13 and gridaniaRank <= 111)
                    or (playerGC == bahamut.grandCompany.IMMORTAL_FLAMES and uldahRank >= 13 and uldahRank <= 111) then
                    proceed = true
                end

                if proceed == true then
                    callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'eventQuestAskExWelcome', gcRep[npcId])
                    while true do
                        local exChoice = callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'eventQuestAskExArea', gcRep[npcId])

                        if exChoice >= 3 then
                            entity.deliveryMenuOpen(player, npcGC, exChoice)
                        else
                            break
                        end
                    end
                else
                    callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'eventQuestCantEx', gcRep[npcId])
                end
            elseif choice == 5 then -- Requested item
                entity.deliveryStatus(player, npcGC)
            else
                break
            end

            wait(1)
        end
    end

    callClientFunction(player, 'eventTalkStepBreak')
    player:endEvent()
end


local function timeToReset(player)
    local seconds = player:getSecondsToWeeklyReset()
    return math.floor(seconds / 3600), math.floor(seconds % 3600 / 60)
end

local function showQuotaFilled(player, delivered, cap)
    local hours, minutes = timeToReset(player)
    callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'pESuppylMaxErrKeyWait', true, hours, minutes, delivered, cap)
end

entity.deliveryMenuInfo = function(player, city, category)
    local gcContents = entity.getWeeklyItems(city, category)
    local supplyChoice = 0

    while true do
        if gcDelivery.bonus[city][category] == 1 then -- Show fourth item if condition is met, otherwise show three.
            supplyChoice = callClientFunction(
                player,
                'delegateEvent',
                player,
                supplyQuest(),
                'pItem',
                gcContents[1].id,
                1,
                gcContents[2].id,
                1,
                gcContents[3].id,
                1,
                gcContents[4].id,
                1
            )
        else
            supplyChoice = callClientFunction(
                player,
                'delegateEvent',
                player,
                supplyQuest(),
                'pItem',
                gcContents[1].id,
                1,
                gcContents[2].id,
                1,
                gcContents[3].id,
                1,
                0,
                0
            )
        end

        local listSlot = (supplyChoice or 0) - 1
        if listSlot >= 1 and listSlot <= (gcDelivery.bonus[city][category] == 1 and 4 or 3) then
            local content = gcContents[listSlot]
            local delivered = entity.getCurrentCount(player, city, category)[listSlot]

            if delivered < content.cap then
                entity.deliveryMenuOpen(player, city, category, listSlot, content)
            else
                showQuotaFilled(player, delivered, content.cap)
            end
        elseif supplyChoice == 1 then
            break
        end

        wait(1)
    end
end


-- Expeditionary turn-ins have no request list, so content is nil and nothing is taken.
entity.deliveryMenuOpen = function(player, city, category, listSlot, content)
    local hqSeals = content and math.ceil(content.seals * 1.5) or 0
    callClientFunction(player, 'eventQuestItemMenuOpen', content and content.id or 0, content and content.seals or 0, hqSeals, category)

    while true do
        local choice, quantity, _, _, itemReference = callClientFunction(player, 'eventQuestItemMenuSelect')

        if choice == false then
            callClientFunction(player, 'eventQuestItemMenuClose')
            break
        end

        if content and choice == true and type(itemReference) == 'table' and
            not entity.handIn(player, city, category, listSlot, content, quantity, itemReference) then
            break
        end

        wait(1)
    end
end


-- Returns false once the delivery menu has been closed.
entity.handIn = function(player, city, category, listSlot, content, quantity, itemReference)
    local outcome = { applied = false, refusal = 'item_unavailable' }

    if itemReference.itemPackage == bahamut.inventoryLocation.NORMAL and
        (itemReference.actorId == nil or itemReference.actorId == player:getID()) then
        outcome = player:deliverGrandCompanySupply(city, category, listSlot, content.id, content.seals,
            math.ceil(content.seals * 1.5), content.cap, itemReference.slot, quantity)
    end

    if outcome.applied then
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.OBTAIN_ITEM, bahamut.messageType.SYSTEM,
            bahamut.grandCompany.sealItem[city], outcome.seals)
        if outcome.delivered < content.cap then
            return true
        end
    end

    callClientFunction(player, 'eventQuestItemMenuClose')

    if outcome.applied or outcome.refusal == 'quota_filled' then
        showQuotaFilled(player, outcome.delivered, content.cap)
    elseif outcome.refusal == 'seal_cap' then
        callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'pESuppylSealMaxErr')
    else
        callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'pETradeErr')
    end

    return false
end



entity.deliveryStatus = function(player, city)
    local gcContents = entity.getWeeklyItems(city, 1)
    local gcCurrent = entity.getCurrentCount(player, city, 1)

    callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'pENPCAskNowTalk', city)
    callClientFunction(
        player,
        'delegateEvent',
        player,
        supplyQuest(),
        'nowSup',
        gcContents[1].id,
        gcCurrent[1],
        gcContents[1].cap,
        gcContents[2].id,
        gcCurrent[2],
        gcContents[2].cap,
        gcContents[3].id,
        gcCurrent[3],
        gcContents[3].cap
    )
    if gcDelivery.bonus[city][1] == 1 then
        callClientFunction(
            player,
            'delegateEvent',
            player,
            supplyQuest(),
            'nowSupAddItem',
            gcContents[4].id,
            gcCurrent[4],
            gcContents[4].cap
        )
    end

    gcContents = entity.getWeeklyItems(city, 2)
    gcCurrent = entity.getCurrentCount(player, city, 2)

    callClientFunction(
        player,
        'delegateEvent',
        player,
        supplyQuest(),
        'nowSup',
        gcContents[1].id,
        gcCurrent[1],
        gcContents[1].cap,
        gcContents[2].id,
        gcCurrent[2],
        gcContents[2].cap,
        gcContents[3].id,
        gcCurrent[3],
        gcContents[3].cap
    )
    if gcDelivery.bonus[city][2] == 1 then
        callClientFunction(
            player,
            'delegateEvent',
            player,
            supplyQuest(),
            'nowSupAddItem',
            gcContents[4].id,
            gcCurrent[4],
            gcContents[4].cap
        )
    end

    local filled, requested = 0, 0
    for category = 1, 2 do
        local contents = entity.getWeeklyItems(city, category)
        local current = entity.getCurrentCount(player, city, category)
        for listSlot = 1, gcDelivery.bonus[city][category] == 1 and 4 or 3 do
            requested = requested + 1
            if current[listSlot] >= contents[listSlot].cap then
                filled = filled + 1
            end
        end
    end

    local hours, minutes = timeToReset(player)
    callClientFunction(player, 'delegateEvent', player, supplyQuest(), 'showSupplyLimit', hours, minutes, filled, requested)
end


entity.getWeeklyItems = function(city, category)
    return gcWeek[gcDelivery.week][city][category]
end

-- The saved variables expire at the weekly reset. The names match the native writer.
entity.getCurrentCount = function(player, city, category)
    local counts = {}
    for listSlot = 1, 4 do
        counts[listSlot] = player:getCharVar(string.format('gcSupply.%d.%d.%d', city, category, listSlot))
    end

    return counts
end

return entity
