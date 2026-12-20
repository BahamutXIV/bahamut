-- Base template every populace actor falls back to when its zone folder
-- holds no child script for it.
function onEventStarted(player, actor)
    _G.HOOK_SOURCE = 'base_template'
end
