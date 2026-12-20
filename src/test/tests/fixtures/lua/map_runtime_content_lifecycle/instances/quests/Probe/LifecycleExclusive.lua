-- An exclusive area that tries to open a second one of itself when armed.
dofile('scripts/globals/interaction/content.lua')

local content = Instance:new({ name = 'LifecycleExclusive' })

function content.onCreate(player, area, director)
    content:begin(area, {})
    _G.LIFECYCLE_EXCLUSIVE_CREATES = (_G.LIFECYCLE_EXCLUSIVE_CREATES or 0) + 1
end

function content.onUpdate(player, area, director)
    if _G.LIFECYCLE_SECOND ~= 1 then
        return
    end

    _G.LIFECYCLE_SECOND = 0
    player:getZone():createContentArea(
        player,
        '/Area/PrivateArea/Content/PrivateAreaMasterSimpleContent',
        'Probe/LifecycleExclusive',
        'LifecycleExclusive',
        'Quest/QuestDirectorMan30001')
end

return content
