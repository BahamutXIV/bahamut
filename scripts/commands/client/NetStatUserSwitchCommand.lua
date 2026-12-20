-----------------------------------
-- Command: Away
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

-- The client sends user status flag 1 (away) and the wanted state, 1 or 0.
-- xivl-client-scripts:docs/text-command-clause-census.md
function commandObject.onEventStarted(player, actor, triggerName, flag, desired)
    if tonumber(flag) == 1 and (tonumber(desired) == 0 or tonumber(desired) == 1) then
        player:setAway(tonumber(desired) == 1)
    end

    player:endEvent()
end

return commandObject
