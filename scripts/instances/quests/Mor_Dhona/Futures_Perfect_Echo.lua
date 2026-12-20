-----------------------------------
-- Content: SimpleContentMan40603
-- Quest: Futures Perfect phase 20, zone 190
-- Wiki: https://bahamut.miraheze.org/wiki/Futures_Perfect
-- The cave of the Echo: five children on a ledge and the way out. No combat.
-----------------------------------

local contentName = 'SimpleContentMan40603'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

-- The man40645 cut file's child marks.
-- motionPack is the c021 fid bank of each child's looping man40645 motion.
local children =
{
    { classId = bahamut.enpcClass.SHUDDERING_CHILD, uniqueId = 'Man406_Shuddering_Child', x = 297.082, y = 55.079, z = -799.032, rot = -1.654, motionPack = 1035 },
    { classId = bahamut.enpcClass.COWERING_CHILD,   uniqueId = 'Man406_Cowering_Child',   x = 297.875, y = 55.092, z = -799.131, rot = -1.669, motionPack = 1077 },
    { classId = bahamut.enpcClass.SHIVERING_CHILD,  uniqueId = 'Man406_Shivering_Child',  x = 296.658, y = 55.082, z = -800.051, rot = -1.264, motionPack = 1081 },
    { classId = bahamut.enpcClass.CRIED_OUT_CHILD,  uniqueId = 'Man406_Cried_Out_Child',  x = 297.587, y = 55.143, z = -800.158, rot = -1.211, motionPack = 1035 },
    { classId = bahamut.enpcClass.TERRIFIED_CHILD,  uniqueId = 'Man406_Terrified_Child',  x = 296.570, y = 55.074, z = -799.549, rot = -1.764, motionPack = 1081 },
}

-- Quest marker 11001904 at mesh y, facing like the man40650 legatus mark.
local exitTrigger =
{
    classId = bahamut.enpcClass.ECHO_CAVE_EXIT_TRIGGER,
    uniqueId = 'Man406_Echo_Cave_Trigger',
    x = 227.760,
    y = 62.957,
    z = -788.860,
    rot = 2.381,
}

function content.onCreate(starterPlayer, contentArea, director)
    local members = {}
    for _, entry in ipairs(children) do
        local handle = contentArea:spawnActor(entry.classId, entry.uniqueId, entry.x, entry.y, entry.z, entry.rot,
            entry.motionPack)
        if handle ~= nil then
            members[#members + 1] = handle
        end
    end

    local exit = contentArea:spawnActor(exitTrigger.classId, exitTrigger.uniqueId,
        exitTrigger.x, exitTrigger.y, exitTrigger.z, exitTrigger.rot, 0)
    if exit ~= nil then
        members[#members + 1] = exit
    end

    -- Static: retail's cave ring stays centred on the landing.
    local ring = getWorldManager().spawnBattleNpcById(
        bahamut.battleNpcSpawn.MOR_DHONA.CONTENT_PRIVATE_AREA_RANGE_2, contentArea)
    if ring ~= nil then
        members[#members + 1] = ring
    end

    director:addMember(starterPlayer)
    director:addMember(director)
    for i = 1, #members do
        director:addMember(members[i])
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    content:ownerLeft(starterPlayer, area)
end

return content
