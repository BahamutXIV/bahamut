-----------------------------------
-- Command: Linkshell Invite
-----------------------------------

---@type BahamutClientCommand
local commandObject = {}

function commandObject.onEventStarted(player, actor, triggerName, linkshellName, inviteeName, arg2, arg3, actorId)
    -- Name form carries the invitee character name; target form carries the actor in the fifth slot.
    local target = actorId
    if type(inviteeName) == 'string' and inviteeName ~= '' then
        target = inviteeName
    end

    target = bahamut.eventActor.idOf(target)
    if target ~= nil then
        getWorldManager():requestWorldLinkshellInviteMember(player, linkshellName, target)
    end

    player:endEvent()
end

return commandObject
