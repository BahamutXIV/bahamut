-- Reached only through the traits declared for LifecycleRouted.
local content = {}

function content.onCreate(player, area, director)
    _G.LIFECYCLE_ROUTED_CREATES = (_G.LIFECYCLE_ROUTED_CREATES or 0) + 1
end

return content
