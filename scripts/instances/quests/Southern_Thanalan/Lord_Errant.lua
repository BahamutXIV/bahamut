-----------------------------------
-- Content: SimpleContentMan30802
-- Quest: Lord Errant phase 10, zone 174
-- Wiki: https://bahamut.miraheze.org/wiki/Lord_Errant
-- The Paglth'an cell: two tempered prisoners, the Path companion and the cave exit. No combat.
-----------------------------------

local contentName = 'SimpleContentMan30802'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

-- x and z are the quest markers (xivl-client-data:manifests/tables.json quest_marker.csv rows 11001705 to 11001708); y is a calibration.
local prisoners =
{
    { classId = bahamut.enpcClass.CLOUDY_EYED_PRISONER, uniqueId = 'Man308_Cloudy_Eyed_Prisoner', x = 1001.880, y = 308.500, z = 982.000, rot = -0.300 },
    { classId = bahamut.enpcClass.EMOTIONLESS_PRISONER, uniqueId = 'Man308_Emotionless_Prisoner', x = 1004.170, y = 308.500, z = 982.160, rot = -0.763 },
}

local companionPost = { x = 992.240, y = 309.542, z = 979.310, rot = 0.918 }

-- The cave exit is the approach trigger class under the registry's alternate unique id.
local caveExitTrigger = { classId = bahamut.enpcClass.PAGLTHAN_APPROACH_TRIGGER, uniqueId = 'Man308_Cave_Exit_Trigger', x = 991.840, y = 311.200, z = 962.520, rot = 0.000 }

function content.onCreate(starterPlayer, contentArea, director)
    content:begin(contentArea, { ownerId = starterPlayer.actorId, entrySaid = false })

    local members = {}
    for _, entry in ipairs(prisoners) do
        local handle = contentArea:spawnActor(entry.classId, entry.uniqueId,
            entry.x, entry.y, entry.z, entry.rot, 0)
        if handle ~= nil then
            members[#members + 1] = handle
        end
    end

    local pathCompanion = contentArea:spawnActor(
        starterPlayer:getSNpcActorClassId(), 'Path_Companion',
        companionPost.x, companionPost.y, companionPost.z, companionPost.rot, 0, starterPlayer:getSNpcNickname())
    if pathCompanion ~= nil then
        members[#members + 1] = pathCompanion
    end

    local caveExit = contentArea:spawnActor(caveExitTrigger.classId, caveExitTrigger.uniqueId,
        caveExitTrigger.x, caveExitTrigger.y, caveExitTrigger.z, caveExitTrigger.rot, 0)
    if caveExit ~= nil then
        members[#members + 1] = caveExit
    end

    director:addMember(starterPlayer)
    director:addMember(director)
    for i = 1, #members do
        director:addMember(members[i])
    end

    director:startContentGroup()
end

-- The content transfer already leads with "You have entered an instance." (34108), so the
-- tick adds only the bound line, retail's order (5bcdxpR9cIs 00:05:59 to 00:06:09).
function content.onUpdate(starterPlayer, area)
    if not area then return end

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
