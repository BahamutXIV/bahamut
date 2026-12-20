-----------------------------------
-- Inventory Errors
-- GENERATED from data/enums/inv_error.yaml; names pinned in data/enums/inv_error.yaml. Do not edit.
-----------------------------------

bahamut = bahamut or {}

---@enum bahamut.invError
bahamut.invError =
{
    SUCCESS            = 0,
    FULL               = 1,
    ALREADY_HAS_UNIQUE = 2,
    SYSTEM_ERROR       = 3,
}
