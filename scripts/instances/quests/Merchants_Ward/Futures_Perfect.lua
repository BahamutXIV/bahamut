-----------------------------------
-- Content: SimpleContentMan40601
-- Quest: Futures Perfect phases 0 and 5, zone 181
-- Wiki: https://bahamut.miraheze.org/wiki/Futures_Perfect
-- The Hall of the First Step briefing: six Resistance members, Minfilia and the Path companion. No combat.
-----------------------------------

local contentName = 'SimpleContentMan40601'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

-- Owner-measured Hall posts for the six talkers, Minfilia and the companion.
local briefers =
{
    { classId = bahamut.enpcClass.ALA_MHIGAN_RESISTANCE_CAPTAIN,   uniqueId = 'Man406_Resistance_Leader', x = -123.516, y = 1.200, z = -162.604, rot = -1.216, motionPack = 0 },
    { classId = bahamut.enpcClass.BRUTISH_RESISTANCE_MEMBER,       uniqueId = 'Man406_Resistance_Hf',     x = -125.457, y = 1.200, z = -163.905, rot = 0.193,  motionPack = 0 },
    -- Without idle motion pack 1041 he stands arms out.
    { classId = bahamut.enpcClass.STRAPPING_RESISTANCE_MEMBER,     uniqueId = 'Man406_Resistance_Rd',     x = -133.621, y = 1.000, z = -156.814, rot = 1.608,  motionPack = 1041 },
    { classId = bahamut.enpcClass.DISPASSIONATE_RESISTANCE_MEMBER, uniqueId = 'Man406_Resistance_Rrm',    x = -125.272, y = 1.200, z = -163.071, rot = 0.215,  motionPack = 0 },
    { classId = bahamut.enpcClass.HARDENED_REBEL_WARRIOR,          uniqueId = 'Man406_Resistance_Bb',     x = -126.207, y = 1.203, z = -157.707, rot = 2.051,  motionPack = 0 },
    { classId = bahamut.enpcClass.CAREWORN_REBEL_WARRIOR,          uniqueId = 'Man406_Resistance_Hf2',    x = -133.940, y = 1.000, z = -163.381, rot = 1.565,  motionPack = 0 },
}

-- Idle motion pack 1017 from her public office spawn row 2142.
local minfiliaPost = { x = -120.469, y = 1.203, z = -161.444, rot = -1.546, motionPack = 1017 }
local companionPost = { x = -123.521, y = 1.203, z = -157.806, rot = -3.137 }
-- The public east door's point. Its spawn record narrows the circle to the door class's radius 3.
local exitDoorPost = { x = -134.500, y = 1.000, z = -160.000, rot = 0.000 }

function content.onCreate(starterPlayer, contentArea, director)
    content:begin(contentArea, { ownerId = starterPlayer.actorId, entrySaid = false })

    local members = {}
    for _, entry in ipairs(briefers) do
        local handle = contentArea:spawnActor(entry.classId, entry.uniqueId,
            entry.x, entry.y, entry.z, entry.rot, entry.motionPack)
        if handle ~= nil then
            members[#members + 1] = handle
        end
    end

    local minfilia = contentArea:spawnActor(bahamut.enpcClass.MINFILIA, 'Man406_Hall_Minfilia',
        minfiliaPost.x, minfiliaPost.y, minfiliaPost.z, minfiliaPost.rot, minfiliaPost.motionPack)
    if minfilia ~= nil then
        members[#members + 1] = minfilia
    end

    local pathCompanion = contentArea:spawnActor(
        starterPlayer:getSNpcActorClassId(), 'Path_Companion',
        companionPost.x, companionPost.y, companionPost.z, companionPost.rot, 0, starterPlayer:getSNpcNickname())
    if pathCompanion ~= nil then
        members[#members + 1] = pathCompanion
    end

    local exitDoor = contentArea:spawnActor(bahamut.enpcClass.OFFICE_EAST_DOOR, 'Man406_Hall_Office_E_Door',
        exitDoorPost.x, exitDoorPost.y, exitDoorPost.z, exitDoorPost.rot, 0)
    if exitDoor ~= nil then
        members[#members + 1] = exitDoor
    end

    director:addMember(starterPlayer)
    director:addMember(director)
    for i = 1, #members do
        director:addMember(members[i])
    end

    director:startContentGroup()
end

-- The content transfer already leads with "You have entered an instance." (34108), so the
-- tick adds only the bound line, retail's order (Do1YA267ZOk 02:02-02:10, x8IacxNOFKI 00:50-00:56).
function content.onUpdate(starterPlayer, area)
    if not area then return end

    if content:ownerLeft(starterPlayer, area) then return end

    local state = content:runOf(area)
    if not state or state.entrySaid then return end

    local owner = content:firstPlayer(area)

    -- Pre-apply tick: the landing reaches the session on a later tick.
    if owner == nil or not bahamut.utils.hasLivePosition(owner) then
        return
    end

    state.entrySaid = true
    content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
end

content.onAbort = content:clearOnAbort()

return content
