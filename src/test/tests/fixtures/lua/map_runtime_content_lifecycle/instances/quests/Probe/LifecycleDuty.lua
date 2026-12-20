-- A private-area duty with its own onDestroy. It records what it saw so a
-- test can read it back, and finishes or starts a second run on request.
dofile('scripts/globals/interaction/content.lua')

_G.LIFECYCLE_CHUNK_LOADS = (_G.LIFECYCLE_CHUNK_LOADS or 0) + 1

local content = Instance:new({ name = 'LifecycleDuty' })

function content.onCreate(player, area, director)
    content:begin(area, { marker = 77 })
    _G.LIFECYCLE_CREATES = (_G.LIFECYCLE_CREATES or 0) + 1
    _G.LIFECYCLE_AREA_RUN_ID = area.runId
    _G.LIFECYCLE_DIRECTOR_RUN_ID = director.runId
end

function content.onUpdate(player, area, director)
    if _G.LIFECYCLE_OPENING == 1 then
        _G.LIFECYCLE_OPENING = 0
        player:getZone():createContentArea(
            player,
            '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
            'Probe/LifecycleNoTrusts',
            _G.LIFECYCLE_OPENING_NAME,
            'Quest/QuestDirectorMan30001')
    end

    local run = content:runOf(area)
    _G.LIFECYCLE_SEEN_MARKER = run and run.marker or -1
    if _G.LIFECYCLE_FINISH ~= 1 then
        return
    end

    _G.LIFECYCLE_FINISH = 0
    area:contentFinished()
    if _G.LIFECYCLE_AGAIN == 1 then
        _G.LIFECYCLE_AGAIN = 0
        player:getZone():createContentArea(
            player,
            '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
            'Probe/LifecycleDuty',
            'LifecycleDuty',
            'Quest/QuestDirectorMan30001')
    end
end

function content.onDestroy(player, area, director)
    _G.LIFECYCLE_DESTROYS = (_G.LIFECYCLE_DESTROYS or 0) + 1
    _G.LIFECYCLE_DESTROY_RUN_ID = area.runId
    content:clearRun(content:runOf(area))
end

return content
