function onEventStarted(player, actor, triggerName, pushCommand, unk1, unk2, unk3, ownerActorId, unk4, unk5, unk6, unk7)
    -- The client sends the owner as an actor reference.
    actor = player:getActorInInstance(ownerActorId.actorId)

    if actor ~= nil then
        if actor:getActorClassId() == 1200052 then
            player:kickEvent(actor, 'commandJudgeMode', 'commandJudgeMode')
        else
            printf('TEST')
            player:kickEvent(actor, 'pushCommand', 'pushCommand')
        end
    else
        player:endEvent()
    end
end
