-----------------------------------
-- Command: ConfirmRaise (24306)
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, variation, answer)
    -- xivl-client-scripts:docs/confirm-prompt-client-contracts.md, answer tuple.
    if type(variation) == 'number' and type(answer) == 'number' then
        player:resolveRaiseOffer(variation, answer)
    end

    player:endEvent()
end

return commandObject
