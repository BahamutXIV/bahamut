-----------------------------------
-- Player
-- Character first-login loadouts and shared login hooks
-----------------------------------

bahamut = bahamut or {}

---@type BahamutPlayerScript
local playerObject = {}

local function initClassItems(player)
    local classId = player.charaWork.parameterSave.state_mainSkill[0]
    local loadout = bahamut.starterProfile.classLoadouts[classId]
    if loadout ~= nil then
        local items, quantities, equipmentSlots, sourceSlots = {}, {}, {}, {}
        local equipment = player:getEquipment()
        for index, itemId in ipairs(loadout.items) do
            local slot = loadout.equipmentSlots[index]
            if slot ~= bahamut.equipmentSlot.PACK or equipment:getItemAtSlot(slot) == nil then
                sourceSlots[#sourceSlots + 1] = #items
                items[#items + 1] = itemId
                quantities[#quantities + 1] = loadout.quantities[index]
                equipmentSlots[#equipmentSlots + 1] = slot
            end
        end

        if player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItems(items, quantities) ~= 0 then
            return nil
        end

        equipment:set(equipmentSlots, sourceSlots, bahamut.inventoryLocation.NORMAL)
        return #items
    end

    return 0
end

local function initRaceItems(player, sourceSlot)
    local loadout = bahamut.starterProfile.tribeLoadouts[player.playerWork.tribe]
    if loadout ~= nil then
        player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItems(loadout)
    end

    player:getEquipment():set(
        { bahamut.equipmentSlot.UNDERSHIRT, bahamut.equipmentSlot.UNDERGARMENT },
        { sourceSlot, sourceSlot + 1 },
        bahamut.inventoryLocation.NORMAL)
    return sourceSlot + 2
end

local function initGuardianItem(player, sourceSlot)
    local itemId = bahamut.starterProfile.guardianLoadouts[player.playerWork.guardian]
    if itemId ~= nil then
        player:getItemPackage(bahamut.inventoryLocation.NORMAL):addItem(itemId)
        player:getEquipment():set(
            { bahamut.equipmentSlot.RIGHT_FINGER },
            { sourceSlot },
            bahamut.inventoryLocation.NORMAL)
    end
end

local function hasStarterEquipment(player)
    local classId = player.charaWork.parameterSave.state_mainSkill[0]
    local loadout = bahamut.starterProfile.classLoadouts[classId]
    if loadout == nil then
        return false
    end

    local equipment = player:getEquipment()
    for _, slot in ipairs(loadout.equipmentSlots) do
        -- PACK can be empty after ammunition consumption.
        if slot ~= bahamut.equipmentSlot.PACK and equipment:getItemAtSlot(slot) == nil then
            return false
        end
    end

    return equipment:getItemAtSlot(bahamut.equipmentSlot.UNDERSHIRT) ~= nil and
        equipment:getItemAtSlot(bahamut.equipmentSlot.UNDERGARMENT) ~= nil
end

local function initStarterPack(player)
    if player:getEquipment():getItemAtSlot(bahamut.equipmentSlot.PACK) ~= nil then
        return true
    end

    local classId = player.charaWork.parameterSave.state_mainSkill[0]
    local loadout = bahamut.starterProfile.classLoadouts[classId]
    local packIndex
    for index, slot in ipairs(loadout.equipmentSlots) do
        if slot == bahamut.equipmentSlot.PACK then
            packIndex = index
            break
        end
    end

    if packIndex == nil then
        return false
    end

    local itemId = loadout.items[packIndex]
    local package = player:getItemPackage(bahamut.inventoryLocation.NORMAL)
    local function findPackItem()
        for slot = 0, package.capacity - 1 do
            local item = package:getItemAtSlot(slot)
            if item ~= nil and item.itemId == itemId and item.quality == 1 and item.quantity > 0 then
                return item.slot
            end
        end
    end

    local sourceSlot = findPackItem()
    if sourceSlot == nil then
        package:addItems({ itemId }, { loadout.quantities[packIndex] })
        sourceSlot = findPackItem()
    end

    if sourceSlot == nil then
        return false
    end

    player:getEquipment():set({ bahamut.equipmentSlot.PACK }, { sourceSlot }, bahamut.inventoryLocation.NORMAL)
    return true
end

function playerObject.onBeginLogin(player)
    bahamut.quest.clearCompletions(player:getID())
    bahamut.innDream.onLogin(player)

    local firstLogin = player:getPlaytime(false) == 0
    if firstLogin then
        local starterIncomplete = not hasStarterEquipment(player)
        local isArcher = player.charaWork.parameterSave.state_mainSkill[0] == bahamut.classId.ARC
        local arrowsGranted = isArcher and player:getCharVar('StarterArcherArrows') ~= 0
        local initialized = false
        -- Normal inventory is packed; slot zero distinguishes a fresh gear set from saved gear.
        if starterIncomplete and not arrowsGranted and
            player:getItemPackage(bahamut.inventoryLocation.NORMAL):getItemAtSlot(0) == nil then
            local sourceSlot = initClassItems(player)
            if sourceSlot == nil then
                return
            end

            sourceSlot = initRaceItems(player, sourceSlot)
            initGuardianItem(player, sourceSlot)
            initialized = true
        end

        if isArcher and not arrowsGranted then
            if initialized or not starterIncomplete or initStarterPack(player) then
                player:setCharVar('StarterArcherArrows', 1)
            end
        end
    end

    bahamut.tutorial.onLogin(player, firstLogin)
end

-- Required player hook; starter gear is pending before zone-in.
function playerObject.onLogin(_player) end

-- Optional hooks a module overrides. onZoneInComplete runs once per arrival after the
-- client finishes loading the zone. onClassLevelChanged runs when the active class, job or
-- class level changed.
function playerObject.onZoneInComplete(_player) end

function playerObject.onClassLevelChanged(_player) end

return playerObject
