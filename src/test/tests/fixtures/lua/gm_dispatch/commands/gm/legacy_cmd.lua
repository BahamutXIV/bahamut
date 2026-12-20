local commandObject = {}

local properties =
{
    permissions = 0,
    parameters = 's',
    description =
    [[
Legacy command shape: properties table is local, not attached to the
returned module.
]],
}

function commandObject.onTrigger(player, argc, size)
end

return commandObject
