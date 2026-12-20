local commandObject = {}

commandObject.cmdprops =
{
    permission = 0,
    parameters = 'b',
}

function commandObject.onTrigger(player, raw)
    _G.gmDispatchRawLine = raw
end

return commandObject
