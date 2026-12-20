-- Its onCreate finishes the area, then records a create that cannot apply, so
-- native unwinds a finished half-built area. onDestroy fired at the finish and
-- must not fire again.
local content = {}

function content.onCreate(player, area, director)
    area:contentFinished()
    -- No such zone: the action fails after the finish applied.
    player:getZone():createContentArea(
        player,
        '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        'Probe/LifecycleDuty',
        'LifecycleDuty',
        'Quest/QuestDirectorMan30001',
        999999)
end

function content.onDestroy(player, area, director)
    _G.LIFECYCLE_FINISH_FAIL_DESTROYS = (_G.LIFECYCLE_FINISH_FAIL_DESTROYS or 0) + 1
end

return content
