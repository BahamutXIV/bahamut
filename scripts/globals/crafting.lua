-----------------------------------
-- Crafting
-- Facility selection and purchase flow.
-----------------------------------

bahamut = bahamut or {}
bahamut.crafting = bahamut.crafting or {}

-- Zero marks a generic provider that sells only tier one.
local providerClassByActor =
{
    [bahamut.actorClassGraphic.ID_1600017] = bahamut.classId.CRP,
    [bahamut.actorClassGraphic.ID_1001458] = bahamut.classId.BSM,
    [bahamut.actorClassGraphic.ID_1000163] = bahamut.classId.ARM,
    [bahamut.actorClassGraphic.ID_1600040] = bahamut.classId.GSM,
    [bahamut.actorClassGraphic.ID_1600018] = bahamut.classId.LTW,
    [bahamut.actorClassGraphic.ID_1600041] = bahamut.classId.WVR,
    [bahamut.actorClassGraphic.ID_1600039] = bahamut.classId.ALC,
    [bahamut.actorClassGraphic.ID_1000159] = bahamut.classId.CUL,
    [bahamut.actorClassGraphic.ID_1000613] = 0,
    [bahamut.actorClassGraphic.ID_1500094] = 0,
    [bahamut.actorClassGraphic.ID_1500099] = 0,
    [bahamut.actorClassGraphic.ID_1500114] = 0,
    [bahamut.actorClassGraphic.ID_1500115] = 0,
    [bahamut.actorClassGraphic.ID_1500116] = 0,
}

function bahamut.crafting.providerClass(actorClassId)
    return providerClassByActor[tonumber(actorClassId) or 0]
end

function bahamut.crafting.price(actorClassId, tier)
    local providerClass = bahamut.crafting.providerClass(actorClassId)
    tier = tonumber(tier) or 0
    if providerClass == nil or tier < 1 or tier > 3 or tier % 1 ~= 0 or
        (providerClass == 0 and tier ~= 1) then
        return -1
    end

    if tier == 1 then return 200 end

    if tier == 2 then return 400 end

    return 1000
end

function bahamut.crafting.purchase(player, npc, tier)
    if type(tier) ~= 'number' or tier % 1 ~= 0 or tier < 1 or tier > 3 or
        player == nil or npc == nil or type(player.purchaseCraftingFacility) ~= 'function' then
        return false
    end

    local actorClassId = type(npc.getActorClassId) == 'function' and
        tonumber(npc:getActorClassId()) or 0
    local price = bahamut.crafting.price(actorClassId, tier)
    if price < 0 then
        player:sendMessage(bahamut.messageType.SYSTEM, '',
            'Crafting facilities are not available here.')
        return false
    end

    local confirmed = callClientFunction(player, 'confirmUseFacility', player, price)
    if confirmed ~= true and confirmed ~= 1 then
        return false
    end

    return player:purchaseCraftingFacility(actorClassId, tier) == true
end

return bahamut.crafting
