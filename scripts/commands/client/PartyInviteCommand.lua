-----------------------------------
-- Command: Party Invite
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, name, arg1, arg2, arg3, actorId)
    -- The context menu sends a numeric variation in the name slot and the
    -- target in actorId.
    local target = actorId
    if type(name) == 'string' and name ~= '' then
        target = name
    end

    target = bahamut.eventActor.idOf(target)

    if target ~= nil then
        getWorldManager():requestWorldPartyInvite(player, target)
    end

    player:endEvent()
end

return commandObject
