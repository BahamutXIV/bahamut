local commandObject = {}

commandObject.cmdprops =
{
    permission = 0,
    parameters = '',
}

function commandObject.onTrigger(player)
    _G.gmModuleCommandRan = 'alpha'
end

return commandObject
