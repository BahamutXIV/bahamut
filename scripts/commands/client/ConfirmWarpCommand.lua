-----------------------------------
-- Command: ConfirmWarp (24304)
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, variation, answer)
    -- Close the command before an accepted offer starts its zone change.
    player:endEvent()
    if type(variation) == 'number' and type(answer) == 'number' then
        player:resolvePartyTeleportOffer(variation, answer)
    end
end

return commandObject
