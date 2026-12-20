-----------------------------------
-- Command: Party Join
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, name)
    -- xivl-client-scripts:docs/linkshell-party-command-contracts.md, PartyJoin 24204.
    if type(name) == 'string' and name ~= '' then
        getWorldManager():requestWorldPartyJoin(player, name)
    end

    player:endEvent()
end

return commandObject
