-- Its onCreate fails, so native unwinds the half-built area and must still
-- give onDestroy its one call.
local content = {}

function content.onCreate(player, area, director)
    error('lifecycle create failed')
end

function content.onDestroy(player, area, director)
    _G.LIFECYCLE_FAIL_DESTROYS = (_G.LIFECYCLE_FAIL_DESTROYS or 0) + 1
    _G.LIFECYCLE_FAIL_RUN_ID = area.runId
end

return content
