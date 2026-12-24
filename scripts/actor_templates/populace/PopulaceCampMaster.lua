-----------------------------------
-- Template: Populace Camp Master
-----------------------------------

---@type BahamutActorScript
local entity = {}

-- Gatewarden actor class -> { camp, favored registration fee in gil }.
-- https://github.com/XIVLegacy/xivl-captures/blob/d7e2374521e07cf549f002033ba8c4b37ce12c13/studies/teleport-favored-destinations/derived/evidence-map.md
local camps =
{
    [1500007] = { bahamut.aetheryte.CAMP_BEARDED_ROCK, 500 },
    [1000361] = { bahamut.aetheryte.CAMP_SKULL_VALLEY, 1000 },
    [1500008] = { bahamut.aetheryte.CAMP_BALD_KNOLL, 4000 },
    [1500009] = { bahamut.aetheryte.CAMP_BLOODSHORE, 2000 },
    [1500010] = { bahamut.aetheryte.CAMP_IRON_LAKE, 4000 },
    [1500068] = { bahamut.aetheryte.CAMP_BENTBRANCH, 500 },
    [1500069] = { bahamut.aetheryte.CAMP_NINE_IVIES, 4000 },
    [1500070] = { bahamut.aetheryte.CAMP_EMERALD_MOSS, 1000 },
    [1500071] = { bahamut.aetheryte.CAMP_CRIMSON_BARK, 5000 },
    [1500072] = { bahamut.aetheryte.CAMP_TRANQUIL, 2000 },
    [1500073] = { bahamut.aetheryte.CAMP_BLACK_BRUSH, 500 },
    [1500074] = { bahamut.aetheryte.CAMP_DRYBONE, 1000 },
    [1500075] = { bahamut.aetheryte.CAMP_HORIZON, 2000 },
    [1500076] = { bahamut.aetheryte.CAMP_BLUEFOG, 5000 },
    [1500077] = { bahamut.aetheryte.CAMP_BROKEN_WATER, 4000 },
    [1500078] = { bahamut.aetheryte.CAMP_DRAGONHEAD, 4000 },
    [1500079] = { bahamut.aetheryte.CAMP_CROOKED_FORK, 4000 },
    [1500080] = { bahamut.aetheryte.CAMP_GLORY, 3000 },
    [1500081] = { bahamut.aetheryte.CAMP_EVER_LAKES, 5000 },
    [1500082] = { bahamut.aetheryte.CAMP_RIVERSMEET, 4000 },
    [1500083] = { bahamut.aetheryte.CAMP_BRITTLEBARK, 5000 },
    [1500084] = { bahamut.aetheryte.CAMP_REVENANTS_TOLL, 5000 },
}

-- An empty slot fills in order; only a full list lets the client pick a slot.
local function isOfferedSlot(slots, choice, destination)
    local firstEmpty = nil
    for slot = 1, 3 do
        if slots[slot] == destination then
            return false
        end

        if slots[slot] == 0 and firstEmpty == nil then
            firstEmpty = slot
        end
    end

    if firstEmpty ~= nil then
        return choice == firstEmpty
    end

    return choice == 1 or choice == 2 or choice == 3
end

local function registerFavored(player, slot, destination, fee)
    local currency = player:getItemPackage(bahamut.inventoryLocation.CURRENCY)
    if currency == nil or not currency:hasItem(bahamut.item.GIL, fee) then
        player:sendGameMessage(player, getWorldMaster(), bahamut.gameMessage.NOT_ENOUGH_GIL, bahamut.messageType.SYSTEM)
        return
    end

    -- Actions apply in order and stop at the first failure, so a failed save never charges.
    player:setFavoredAetheryte(slot, destination)
    currency:removeItem(bahamut.item.GIL, fee)
end

entity.init = function(npc)
    return false, false, 0, 0
end

entity.onEventStarted = function(player, npc, triggerName)
    if bahamut and bahamut.guildleve and bahamut.guildleve.handleDeliveryEvent
        and bahamut.guildleve.handleDeliveryEvent(player) then
        return
    end

    local camp = camps[npc:getActorClassId()]
    local slots = bahamut.aetheryte.getFavored(player)
    local choice = callClientFunction(player, 'defTalk', player, slots[1], slots[2], slots[3])

    if camp ~= nil and isOfferedSlot(slots, choice, camp[1]) then
        registerFavored(player, choice, camp[1], camp[2])
    end

    player:endEvent()
end

return entity
