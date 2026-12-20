-----------------------------------
-- Consumables
-- Food and medicine use through bahamut.itemUse.
-- Effects come from the generated catalog, and one item is consumed only
-- after the requested effect succeeds.
--
-- Food prepares an exact owned stack request. Native inventory/status persistence
-- owns its contribution, replacement, expiry and presentation after the save.
-- Usable food with no generated profile takes the EXP-only path.
-- Profiles with magical-critical potency are refused before debit.
-- Native use applies the HQ effect and duration multipliers from the stack.
-- Medicine retains its existing effect and enmity boundaries. A chance raise
-- passes its chance to the native raise, which validates the target and rolls.
-----------------------------------

require('globals/item')

bahamut = bahamut or {}
bahamut.consumables = bahamut.consumables or {}
bahamut.consumables.pending = bahamut.consumables.pending or {}

local function actorKey(player)
    if player ~= nil and type(player.getID) == 'function' then
        return player:getID()
    end

    return nil
end

local function resourceMax(player, resource)
    if player == nil then
        return nil
    end

    local value = nil
    if resource == 'HP' and type(player.getMaxHP) == 'function' then
        value = player:getMaxHP()
    elseif resource == 'MP' then
        value = player.mpMax
    end

    if type(value) ~= 'number' or value <= 0 then
        return nil
    end

    return math.floor(value)
end

local function modAmount(player, effect)
    if type(effect.flat) == 'number' then
        return effect.flat
    end

    if type(effect.percent) == 'number'
        and (effect.modifier == 'HP' or effect.modifier == 'MP') then
        local maxValue = resourceMax(player, effect.modifier)
        if maxValue ~= nil then
            local amount = math.floor(maxValue * effect.percent / 100)
            if type(effect.cap) == 'number' and amount > effect.cap then
                amount = effect.cap
            end

            return amount
        end
    end

    return nil
end

function bahamut.consumables.clear(player, slot)
    local key = actorKey(player)
    local slots = key ~= nil and bahamut.consumables.pending[key] or nil
    local applied = slots ~= nil and slots[slot] or nil
    if applied == nil then
        return
    end

    for _, entry in ipairs(applied) do
        player:subtractMod(entry.modifier, entry.amount)
    end

    slots[slot] = nil
end

local function applyMods(player, slot, effects)
    local key = actorKey(player)
    local applied = {}
    for _, effect in ipairs(effects) do
        if effect.kind == 'mod' then
            local modifier = bahamut.modifier[effect.modifier]
            local amount = modifier ~= nil and modAmount(player, effect) or nil
            if modifier == nil or amount == nil then
                bahamut.log.warn('Consumables: skipping ' .. tostring(effect.modifier)
                    .. ' mod without a computable base stat')
            elseif amount ~= 0 then
                player:addMod(modifier, amount)
                applied[#applied + 1] = { modifier = modifier, amount = amount }
            end
        end
    end

    if key ~= nil then
        bahamut.consumables.pending[key] = bahamut.consumables.pending[key] or {}
        bahamut.consumables.pending[key][slot] = #applied > 0 and applied or nil
    end

    return applied
end

local function readStack(player, itemReference, itemId)
    if type(itemReference) ~= 'table' then
        return nil
    end

    local package = player:getItemPackage(itemReference.itemPackage)
    if package == nil then
        return nil
    end

    local stack = package:getItemAtSlot(itemReference.slot)
    if type(stack) ~= 'table' or stack.itemId ~= itemId
        or type(stack.quantity) ~= 'number' or stack.quantity <= 0 then
        return nil
    end

    return package, stack
end

local function consumeOne(player, itemReference)
    player:getItemPackage(itemReference.itemPackage):removeItemAtSlot(itemReference.slot)
end

local function useFood(player, itemId, itemReference, target)
    local package, stack = readStack(player, itemReference, itemId)
    if package == nil then
        return false
    end

    if type(stack) ~= 'table' or stack.itemId ~= itemId or type(stack.quantity) ~= 'number'
        or stack.quantity <= 0 or type(stack.serverItemId) ~= 'string' or stack.serverItemId == '0'
        or (itemReference.actorId ~= nil and itemReference.actorId ~= player:getID()) then
        return false
    end

    local targetId = target and target.actorId or 0
    return player:useFood(itemReference.itemPackage, itemReference.slot, stack.serverItemId,
        itemId, stack.quantity, stack.quality, targetId) == true
end

local function recoveryAmount(player, effect)
    local maxValue = resourceMax(player, effect.resource)
    if maxValue == nil then
        return nil
    end

    local amount = type(effect.flat) == 'number' and effect.flat or 0
    if type(effect.percent) == 'number' then
        amount = amount + math.floor(maxValue * effect.percent / 100)
    end

    if type(effect.cap) == 'number' and amount > effect.cap then
        amount = effect.cap
    end

    return amount
end

local function useMedicine(player, itemId, itemReference, target, profile)
    if readStack(player, itemReference, itemId) == nil then
        return false
    end

    if itemId == 3020304 or itemId == 3020302 or itemId == 3020303 or itemId == 3020301 or itemId == 3020306 or itemId == 3020307 or itemId == 3020308 then
        if type(player.useHarmfulMedicine) ~= 'function'
            or not player:useHarmfulMedicine(itemReference) then
            return false
        end

        return true
    end

    if itemId == 3020412 then
        if type(player.useTonicMedicine) ~= 'function'
            or not player:useTonicMedicine(itemReference) then
            return false
        end

        return true
    end

    if profile.use == 'attribute' then
        if type(player.useAttributeMedicine) ~= 'function'
            or not player:useAttributeMedicine(itemReference) then
            return false
        end

        return true
    end

    -- These three profiles retain the unknown DEX/Accuracy catalog hold.
    if itemId == 3020518 or itemId == 3020519 or itemId == 3020520 then
        return false
    end

    if itemId == 3020501 or itemId == 3020502 then
        if type(player.useProtectMedicine) ~= 'function'
            or not player:useProtectMedicine(itemReference) then
            return false
        end

        return true
    end

    if itemId == 3020305 or itemId == 3020405 then
        return type(player.useResourceMedicine) == 'function'
            and player:useResourceMedicine(itemReference)
    end

    local resourceOnly = #profile.effects > 0
    for _, effect in ipairs(profile.effects) do
        resourceOnly = resourceOnly and effect.kind == 'recover'
    end

    if resourceOnly then
        if type(player.useResourceMedicine) ~= 'function'
            or not player:useResourceMedicine(itemReference) then
            return false
        end

        player:playAnimation(bahamut.animation.ITEM_USE_GENERIC)
        return true
    end

    if itemId == 3020401 or itemId == 3020402 or itemId == 3020403 or itemId == 3020404
        or itemId == 3020406 or itemId == 3020407 or itemId == 3020408 or itemId == 3020409 then
        if type(player.useCleanseMedicine) ~= 'function'
            or not player:useCleanseMedicine(itemReference) then
            return false
        end

        return true
    end

    local applied = false
    for _, effect in ipairs(profile.effects) do
        if effect.kind == 'recover' then
            local amount = recoveryAmount(player, effect)
            if amount == nil then
                bahamut.log.warn('Consumables: skipping ' .. tostring(effect.resource)
                    .. ' recovery without a max value')
            elseif amount > 0 then
                if effect.resource == 'HP' then
                    player:addHP(amount)
                else
                    player:addMP(amount)
                end

                applied = true
            end
        elseif effect.kind == 'cleanse' then
            player:removeStatusEffect(effect.status)
            applied = true
        elseif effect.kind == 'raise' then
            if type(target) == 'table' and type(target.actorId) == 'number'
                and target.actorId ~= 0 then
                if effect.chance ~= nil then
                    player:raise(target.actorId, effect.chance)
                else
                    player:raise(target.actorId)
                end
            else
                player:raise()
            end

            applied = true
        end
    end

    bahamut.consumables.clear(player, 'medicated')
    local modApplied = applyMods(player, 'medicated', profile.effects)
    player:addStatusEffect(bahamut.statusEffect.MEDICATED, 1, 0, bahamut.medicatedMarkerSeconds, 0)
    local medicated = player.statusEffects:hasStatusEffect(bahamut.statusEffect.MEDICATED)
    if not medicated then
        bahamut.log.warn('Consumables: medicine effect succeeded but Medicated did not stick for item '
            .. tostring(itemId))
    end

    applied = applied or #modApplied > 0 or medicated
    if not applied then
        bahamut.consumables.clear(player, 'medicated')
        return false
    end

    consumeOne(player, itemReference)
    player:playAnimation(bahamut.animation.ITEM_USE_GENERIC)
    return true
end

function bahamut.consumables.use(player, itemId, itemReference, target)
    local profile = bahamut.consumableCatalog[itemId]
    if profile == nil then
        return false
    end

    if profile.family == 'food' then
        return useFood(player, itemId, itemReference, target)
    end

    return useMedicine(player, itemId, itemReference, target, profile)
end

-- Company manuals and the Sanction scroll save through the owned-stack request
-- food uses. Native code owns their status, value and recast.
for _, itemId in ipairs(
    {
        bahamut.item.COMPANY_ISSUE_ENGINEERING_MANUAL_II,
        bahamut.item.COMPANY_ISSUE_SURVIVAL_MANUAL_II,
        bahamut.item.SANCTION,
        bahamut.item.COMPANY_ISSUE_ENGINEERING_MANUAL,
        bahamut.item.COMPANY_ISSUE_SURVIVAL_MANUAL,
    }) do
    bahamut.itemUse.register(itemId, function(player, itemReference, target)
        useFood(player, itemId, itemReference, target)
    end)
end

-- Food the generated catalog has no profile for is EXP-only. Native food use
-- owns the usable-item check and refuses anything else before any debit.
function bahamut.itemUse.fallback(player, itemId, itemReference, target)
    if type(getItemData) ~= 'function' then
        return false
    end

    local item = getItemData(itemId)
    if type(item) ~= 'table' or item.category ~= 'Normal/FoodItem' then
        return false
    end

    useFood(player, itemId, itemReference, target)
    return true
end

for itemId, _ in pairs(bahamut.consumableCatalog) do
    bahamut.itemUse.register(itemId, function(player, itemReference, target)
        bahamut.consumables.use(player, itemId, itemReference, target)
    end)
end
