-----------------------------------
-- Command: Equip Ability
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, equipAbilityWidget, triggername, slot, commandid, unkown, arg1, arg2, arg3, arg4, arg5, arg6)
    -- Keep the raw widget slot with the command id. The map owns argument
    -- validation, active-class checks, first-open selection, removal,
    -- persistence, and projection as one operation.
    player:equipAbility(slot, commandid)

    player:endEvent()
end

return commandObject
