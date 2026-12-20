-----------------------------------
-- Content: SimpleContentMan30401
-- Quest: Forever Taken phase 20, zone 181
-- Wiki: https://bahamut.miraheze.org/wiki/Forever_Taken
-- The Waking Sands main hall after the assembly: the Path companion waits to speak with Minfilia. No combat.
-----------------------------------

local contentName = 'SimpleContentMan30401'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

function content.onCreate(starterPlayer, contentArea, director)
    content:begin(contentArea, { ownerId = starterPlayer.actorId, entrySaid = false })

    -- man30420's end mark for the companion, the upper landing inside door 1 (a scene mark and a
    -- calibration; wG26wYHOFZ4 00:02:38.7 shows it by the hall's pillars). The player lands 2 yalms
    -- to his door-1 side, facing him (GF6LZnzhPRM 00:11:00.7 shows the two together at a door).
    local pathCompanion = contentArea:spawnActor(
        starterPlayer:getSNpcActorClassId(), 'Path_Companion',
        -189.581, -1.999, -184.934, 3.119, 0, starterPlayer:getSNpcNickname())

    director:addMember(starterPlayer)
    director:addMember(director)
    if pathCompanion ~= nil then
        director:addMember(pathCompanion)
    end

    director:startContentGroup()
end

-- The content transfer already leads with "You have entered an instance." (34108), so the
-- tick adds only the bound line, retail's order (GF6LZnzhPRM 00:10:55.7).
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
