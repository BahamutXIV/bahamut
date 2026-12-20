-- Old-style script: assigns its handler at FILE SCOPE, so merely loading the
-- zone folder overwrites whatever onEventStarted is currently assigned. The
-- owner zone must therefore be preloaded before the base-then-child
-- resolution runs, not during it.
function onEventStarted(player, actor)
    _G.HOOK_SOURCE = 'old_style_file_scope'
end
