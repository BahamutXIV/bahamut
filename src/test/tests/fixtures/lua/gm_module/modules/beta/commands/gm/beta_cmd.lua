local commandObject = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = '',
}

function commandObject.onTrigger(player)
    _G.gmModuleCommandRan = 'beta'
end

return commandObject
