-- Takes the base class's default onDestroy, which clears the run.
dofile('scripts/globals/interaction/content.lua')

local content = Instance:new({ name = 'LifecycleDefault' })

function content.onCreate(player, area, director)
    content:begin(area, { marker = 55 })
end

return content
