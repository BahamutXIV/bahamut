-- A no-trust area that finishes on request.
dofile('scripts/globals/interaction/content.lua')

local content = Instance:new({ name = 'LifecycleNoTrusts' })

function content.onCreate(player, area, director)
    content:begin(area, {})
end

function content.onUpdate(player, area, director)
    if _G.LIFECYCLE_NO_TRUSTS_FINISH == 1 then
        _G.LIFECYCLE_NO_TRUSTS_FINISH = 0
        area:contentFinished()
    end
end

return content
