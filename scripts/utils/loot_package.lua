-----------------------------------
-- Loot package alias for client commands
-----------------------------------

bahamut             = bahamut or {}
bahamut.lootPackage = bahamut.lootPackage or {}

-- The client addresses the Loot package as package 4 or 5; 5 is also the backend meld
-- request package, so only the loot commands treat it as an alias for loot.
-- Returns LOOT for either one and any other package unchanged.
function bahamut.lootPackage.resolve(packageId)
    if packageId == bahamut.inventoryLocation.MELD_REQUEST then
        return bahamut.inventoryLocation.LOOT
    end

    return packageId
end
