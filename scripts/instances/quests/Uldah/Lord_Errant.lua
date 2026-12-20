-----------------------------------
-- Content: SimpleContentMan30801
-- Quest: Lord Errant phase 1, zone 209
-- Wiki: https://bahamut.miraheze.org/wiki/Lord_Errant
-- The Gold Court plaza where the Path companion offers Lord Errant. No combat.
-----------------------------------

local contentName = 'SimpleContentMan30801'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

-- Four yalms past the Gold Court trigger spawn row 3072 (sql/actor_spawn_locations.sql),
-- facing the adventurer on it.
local companionPost = { x = -147.633, y = 198.000, z = 164.064, rot = 3.142 }

function content.onCreate(starterPlayer, contentArea, director)
    content:begin(contentArea, { ownerId = starterPlayer.actorId, entrySaid = false })

    local pathCompanion = contentArea:spawnActor(
        starterPlayer:getSNpcActorClassId(), 'Path_Companion',
        companionPost.x, companionPost.y, companionPost.z, companionPost.rot, 0, starterPlayer:getSNpcNickname())

    director:addMember(starterPlayer)
    director:addMember(director)
    if pathCompanion ~= nil then
        director:addMember(pathCompanion)
    end

    director:startContentGroup()
end

-- The content transfer already leads with "You have entered an instance." (34108), so the
-- tick adds only the bound line, retail's order (5bcdxpR9cIs 00:01:03, AhNcd5p6mUo 00:00:10).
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
