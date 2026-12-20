local commandObject = {}

commandObject.cmdprops =
{
    permission = 2,
    parameters = 'is',
}

function commandObject.onTrigger(player, argc, size)
    _G.gmDispatchArgc = argc
    _G.gmDispatchSize = size

    -- Append every invocation from a packet stream.
    _G.gmDispatchCallCount = (_G.gmDispatchCallCount or 0) + 1
end

return commandObject
