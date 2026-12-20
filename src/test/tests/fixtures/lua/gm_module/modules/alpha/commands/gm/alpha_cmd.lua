local commandObject = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

function commandObject.onTrigger(player)
    _G.gmModuleCommandRan = 'alpha'
end

return commandObject
