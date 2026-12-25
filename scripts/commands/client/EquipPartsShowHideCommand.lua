-----------------------------------
-- Command: Display Gear
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- The client sends the part, 1 head or 2 main hand, then 0 to show or 1 to hide.
-- xivl-client-scripts:docs/text-command-clause-census.md#actions-items-and-character-requests
local slotByPart =
{
    [1] = bahamut.equipmentSlot.HEAD,
    [2] = bahamut.equipmentSlot.MAIN_HAND,
}

function commandObject.onEventStarted(player, actor, triggerName, part, hidden)
    local slot = slotByPart[tonumber(part)]
    local hide = tonumber(hidden)
    if slot ~= nil and (hide == 0 or hide == 1) then
        player:setGearHidden(slot, hide == 1)
    end

    player:endEvent()
end

return commandObject
