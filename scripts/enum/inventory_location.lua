-----------------------------------
-- Inventory Containers
-- GENERATED from src/map/actor/character_state.h; names pinned in data/enums/inventory_location.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.inventoryLocation
bahamut.inventoryLocation =
{
    NORMAL                 = 0x0,
    LOOT                   = 0x4,
    MELD_REQUEST           = 0x5,
    BAZAAR                 = 0x7,
    CURRENCY               = 0x63,
    KEYITEMS               = 0x64,
    EQUIPMENT              = 0xFE,
    -- Lua-only: no C++ name; wire meaning unresolved.
    EQUIPMENT_OTHER_PLAYER = 0xF9,
}
