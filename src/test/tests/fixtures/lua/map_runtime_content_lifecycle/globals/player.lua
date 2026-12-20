-- onLogin creates the probe area the test selected with setLifecycleMode.
-- The arm functions let a test make the next content update act.

local areaClass = '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent'
local directorPath = 'Quest/QuestDirectorMan30001'

function setLifecycleMode(mode)
    _G.LIFECYCLE_MODE = mode
end

-- 1 finishes the duty on its next update; 2 also starts a second run.
function armLifecycleFinish(mode)
    _G.LIFECYCLE_FINISH = 1
    _G.LIFECYCLE_AGAIN = mode == 2 and 1 or 0
end

-- The next duty update opens the no-trust area; finishing it ends it.
function armLifecycleOpening(which)
    local names = { 'LifecycleNoTrusts', 'SimpleContent30010', 'SimpleContent30002', 'SimpleContent30079', 'LifecycleDeclaresNothing' }
    _G.LIFECYCLE_OPENING = 1
    _G.LIFECYCLE_OPENING_NAME = names[which]
end

function armLifecycleOpeningFinish(_)
    _G.LIFECYCLE_NO_TRUSTS_FINISH = 1
end

function armLifecycleSecond(_)
    _G.LIFECYCLE_SECOND = 1
end

function onBeginLogin(player)
end

function onLogin(player)
    local mode = _G.LIFECYCLE_MODE or 0
    local zone = player:getZone()
    if mode == 1 then
        zone:createContentArea(player, areaClass, 'Probe/LifecycleDuty', 'LifecycleDuty', directorPath)
    elseif mode == 2 then
        zone:createContentArea(player, areaClass, 'Probe/LifecycleFails', 'LifecycleFails', directorPath)
    elseif mode == 6 then
        zone:createContentArea(player, areaClass, 'Probe/LifecycleFinishFails', 'LifecycleFinishFails', directorPath)
    elseif mode == 3 then
        zone:createContentArea(player, areaClass, 'Probe/Unrelated', 'LifecycleRouted', directorPath)
    elseif mode == 4 then
        zone:createContentArea(player, areaClass, 'Probe/LifecycleExclusive', 'LifecycleExclusive', directorPath)
    elseif mode == 5 then
        zone:createContentArea(player, areaClass, 'Probe/LifecycleDefault', 'LifecycleDefault', directorPath)
    end
end

function onZoneIn(player, zone)
end
