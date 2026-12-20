local commandObject = {}

commandObject.cmdprops =
{
    permission = 0,
    parameters = '',
}

function commandObject.onTrigger(player)
    _G.gmModuleCommandRan = 'core'
end

return commandObject
