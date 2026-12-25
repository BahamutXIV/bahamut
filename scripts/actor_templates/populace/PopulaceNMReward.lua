-----------------------------------
-- Template: Populace NM Reward
-----------------------------------

---@type BahamutActorScript
local entity = {}

entity.init = function(npc)
    return false, false, 0, 0
end

-- Each eventTalkStep0 result, its item, and the payment the client states.
-- That the server charges the stated payment is inferred.
-- xivl-client-scripts:docs/nm-reward-exchange-talk-contract.md#oblation-exchange
-- xivl-client-scripts:docs/nm-reward-exchange-talk-contract.md#runestone-exchange
local exchanges =
{
    [101] = { item = bahamut.item.TEMPLARS_CHAIN_COIF, payment = bahamut.item.ALLAGAN_RUNESTONE_BYREGOT, count = 1 },
    [102] = { item = bahamut.item.TEMPLARS_HAUBERGEON, payment = bahamut.item.ALLAGAN_RUNESTONE_RHALGR, count = 1 },
    [103] = { item = bahamut.item.TEMPLARS_SOLLERETS, payment = bahamut.item.ALLAGAN_RUNESTONE_LLYMLAEN, count = 1 },
    [104] = { item = bahamut.item.TEMPLARS_TASSETS, payment = bahamut.item.ALLAGAN_RUNESTONE_HALONE, count = 1 },
    [105] = { item = bahamut.item.BUCCANEERS_TRICORNE, payment = bahamut.item.ALLAGAN_RUNESTONE_AZEYMA, count = 1 },
    [106] = { item = bahamut.item.BUCCANEERS_SHIRT, payment = bahamut.item.ALLAGAN_RUNESTONE_ALTHYK, count = 1 },
    [107] = { item = bahamut.item.BUCCANEERS_BOOTS, payment = bahamut.item.ALLAGAN_RUNESTONE_MENPHINA, count = 1 },
    [108] = { item = bahamut.item.BUCCANEERS_SASH, payment = bahamut.item.ALLAGAN_RUNESTONE_THALIAK, count = 1 },
    [109] = { item = bahamut.item.HARLEQUINS_CAP, payment = bahamut.item.ALLAGAN_RUNESTONE_NOPHICA, count = 1 },
    [110] = { item = bahamut.item.HARLEQUINS_ACTON, payment = bahamut.item.ALLAGAN_RUNESTONE_NALDTHAL, count = 1 },
    [111] = { item = bahamut.item.HARLEQUINS_TIGHTS, payment = bahamut.item.ALLAGAN_RUNESTONE_NYMEIA, count = 1 },
    [112] = { item = bahamut.item.HARLEQUINS_BELT, payment = bahamut.item.ALLAGAN_RUNESTONE_OSCHON, count = 1 },
    [201] = { item = bahamut.item.IFRITS_CLAWS, payment = bahamut.item.INFERNO_TOTEM, count = 10 },
    [202] = { item = bahamut.item.IFRITS_BLADE, payment = bahamut.item.INFERNO_TOTEM, count = 10 },
    [203] = { item = bahamut.item.IFRITS_BATTLEAXE, payment = bahamut.item.INFERNO_TOTEM, count = 10 },
    [204] = { item = bahamut.item.IFRITS_BOW, payment = bahamut.item.INFERNO_TOTEM, count = 10 },
    [205] = { item = bahamut.item.IFRITS_HARPOON, payment = bahamut.item.INFERNO_TOTEM, count = 10 },
    [206] = { item = bahamut.item.IFRITS_CUDGEL, payment = bahamut.item.INFERNO_TOTEM, count = 10 },
    [207] = { item = bahamut.item.IFRITS_CANE, payment = bahamut.item.INFERNO_TOTEM, count = 10 },
    [208] = { item = bahamut.item.MURDEROUS_MOGFISTS, payment = bahamut.item.KUPO_NUT_CHARM, count = 10 },
    [209] = { item = bahamut.item.MORBID_MOGBLADE, payment = bahamut.item.KUPO_NUT_CHARM, count = 10 },
    [210] = { item = bahamut.item.MALIGNANT_MOGAXE, payment = bahamut.item.KUPO_NUT_CHARM, count = 10 },
    [211] = { item = bahamut.item.MISCHIEVOUS_MOGBOW, payment = bahamut.item.KUPO_NUT_CHARM, count = 10 },
    [212] = { item = bahamut.item.MELANCHOLY_MOGFORK, payment = bahamut.item.KUPO_NUT_CHARM, count = 10 },
    [213] = { item = bahamut.item.MALEFICENT_MOGSTAFF, payment = bahamut.item.KUPO_NUT_CHARM, count = 10 },
    [214] = { item = bahamut.item.MALEVOLENT_MOGWAND, payment = bahamut.item.KUPO_NUT_CHARM, count = 10 },
    [215] = { item = bahamut.item.GARUDAS_TALONS, payment = bahamut.item.VORTEX_TOTEM, count = 40 },
    [216] = { item = bahamut.item.GARUDAS_GAZE, payment = bahamut.item.VORTEX_TOTEM, count = 40 },
    [217] = { item = bahamut.item.GARUDAS_SCREAM, payment = bahamut.item.VORTEX_TOTEM, count = 40 },
    [218] = { item = bahamut.item.GARUDAS_SPINE, payment = bahamut.item.VORTEX_TOTEM, count = 40 },
    [219] = { item = bahamut.item.GARUDAS_BEAK, payment = bahamut.item.VORTEX_TOTEM, count = 40 },
    [220] = { item = bahamut.item.GARUDAS_VAN, payment = bahamut.item.VORTEX_TOTEM, count = 40 },
    [221] = { item = bahamut.item.GARUDAS_WILE, payment = bahamut.item.VORTEX_TOTEM, count = 40 },
}

local function exchange(player, offer)
    local items = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    if not items:hasItem(offer.payment, offer.count) then
        callClientFunction(player, 'eventTalkStep0_1', player)
        return
    end

    local worldMaster = getWorldMaster()
    local status = items:addItem(offer.item, 1, 1)
    if status == bahamut.invError.FULL then
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.INVENTORY_FULL, bahamut.messageType.SYSTEM)
    elseif status == bahamut.invError.ALREADY_HAS_UNIQUE then
        player:sendGameMessage(player, worldMaster, bahamut.gameMessage.UNIQUE_ITEM_LIMIT, bahamut.messageType.SYSTEM, offer.item, 1)
    end

    if status ~= bahamut.invError.SUCCESS then
        return
    end

    items:removeItem(offer.payment, offer.count)
    player:sendGameMessage(player, worldMaster, bahamut.gameMessage.TRADE_ITEM, bahamut.messageType.SYSTEM, offer.payment, 1, offer.item, 1, offer.count, 1)
end

entity.onEventStarted = function(player, npc, triggerName)
    local offer = exchanges[callClientFunction(player, 'eventTalkStep0', player, 0)]
    if offer then
        exchange(player, offer)
    end

    player:endEvent()
end

return entity
