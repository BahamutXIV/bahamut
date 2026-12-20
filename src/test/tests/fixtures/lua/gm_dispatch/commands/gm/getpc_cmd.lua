local commandObject = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 's',
}

function commandObject.onTrigger(player, name)
    local target = getWorldManager():getPCInWorld(name)
    if target == nil then
        _G.gmDispatchGetPcWasNil = 1
        return
    end

    _G.gmDispatchGetPcWasNil = 0
    _G.gmDispatchGetPcActorId = target.actorId
end

return commandObject
