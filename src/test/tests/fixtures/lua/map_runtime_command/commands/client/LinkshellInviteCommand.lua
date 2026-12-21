function onEventStarted(player, actor, triggerName, linkshellName, inviteeName, arg2, arg3, actorId)
    local target = actorId
    if type(inviteeName) == 'string' and inviteeName ~= '' then
        target = inviteeName
    end

    if target ~= nil then
        getWorldManager():requestWorldLinkshellInviteMember(player, linkshellName, target)
    end

    player:endEvent()
end
