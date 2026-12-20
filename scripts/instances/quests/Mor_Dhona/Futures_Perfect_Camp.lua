-----------------------------------
-- Content: SimpleContentMan40604
-- Quest: Futures Perfect phase 25, zone 190
-- Wiki: https://bahamut.miraheze.org/wiki/Futures_Perfect
-- Camp Revenant's Toll after the vision: the Path companion rests by the fence. No combat.
-----------------------------------

local contentName = 'SimpleContentMan40604'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

-- The man40650 PC wake mark (xivl-decomp:docs/resource/man406-scene-actor-records.md) and, as a
-- CALIBRATION, the cut file's snpc mark.
local landing = { x = -205.201, y = 18.645, z = -680.202 }
local companionPost = { x = -203.326, y = 18.686, z = -682.426, rot = 0.238 }
-- Retail walks out in about 15 s and warns before it leaves (Do1YA267ZOk 29:14-29:30).
local cautionDistance = 35.0
local exitDistance = 40.0

function content.onCreate(starterPlayer, contentArea, director)
    content:begin(contentArea, { ownerId = starterPlayer.actorId, entrySaid = false, cautioned = false, done = false })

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

-- Walking out prints 34109, then 34110 and 50012, and leaves the player where they stand (Do1YA267ZOk 29:14-29:30).
local function runBoundary(state, area, starterPlayer, owner)
    local distance = bahamut.utils.horizontalDistance(owner.positionX, owner.positionZ, landing.x, landing.z)
    if distance > exitDistance then
        state.done = true
        content:sendLine(area, bahamut.gameMessage.M34_HAVE_LEFT_INSTANCE)
        content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
        area:contentFinished()
        -- The roster entry carries the live point and facing, but the hook player handle does not.
        getWorldManager():warpToPublicArea(starterPlayer, owner.positionX, owner.positionY, owner.positionZ,
            owner.rotation)
        return
    end

    if distance <= cautionDistance then
        state.cautioned = false
    elseif not state.cautioned then
        state.cautioned = true
        content:sendLine(area, bahamut.gameMessage.LEAVING_INSTANCE)
    end
end

-- The content transfer already leads with 34108, so the tick adds only the bound line (Do1YA267ZOk 29:00-29:04).
function content.onUpdate(starterPlayer, area)
    if not area then return end

    -- The usual way out is a teleport to Ul'dah for the report, which no other path sees.
    if content:ownerLeft(starterPlayer, area) then return end

    local state = content:runOf(area)
    if not state or state.done then return end

    local owner = content:firstPlayer(area)

    -- Pre-apply tick: the landing reaches the session on a later tick.
    if owner == nil or not bahamut.utils.hasLivePosition(owner) then
        return
    end

    if not state.entrySaid then
        state.entrySaid = true
        content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
    end

    runBoundary(state, area, starterPlayer, owner)
end

-- Reached only through zone:contentFailed(), which the GM instance command sends.
content.onAbort = content:clearOnAbort()

return content
