-----------------------------------
-- Content: SimpleContentExc20001
-- Quest: Bloody Baptism phase 5, zone 129
-- Wiki: https://bahamut.miraheze.org/wiki/Bloody_Baptism
-- Swiftperch Tower: six tower lemmings, then two more and the Lord of Swiftperch.
-----------------------------------

local contentName = 'SimpleContentExc20001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local exc200QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.class.marauder.BLOODY_BAPTISM

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Failure restores Nunuba's duty phase; Prog stays at the duty step.
local retryPhase = 5
-- Calibration, not retail: the first wave holds briefly after the entry lines.
local engageDelaySeconds = 3
-- Calibration, not retail: the win follows the last kill after a short pause.
local settleDelaySeconds = 2
-- A spawn that never reaches the roster inside this window fails the duty.
local spawnArrivalGraceSeconds = 10

-- Nunuba's own post in Limsa Lominsa, where the duty was entered and ends.
local publicEject = { x = -753.440, y = 8.190, z = 398.010, rot = 0.120, zoneId = bahamut.zone.LIMSA_LOMINSA_230 }

local firstWave =
{
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.TOWER_LEMMING_1,
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.TOWER_LEMMING_2,
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.TOWER_LEMMING_3,
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.TOWER_LEMMING_4,
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.TOWER_LEMMING_5,
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.TOWER_LEMMING_6,
}
local secondWave =
{
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.TOWER_LEMMING_7,
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.TOWER_LEMMING_8,
    bahamut.battleNpcSpawn.WESTERN_LA_NOSCEA.LORD_OF_SWIFTPERCH_1,
}

local failDuty

local function spawnWave(state, area, director, spawnIds, key, elapsed)
    for i = 1, #spawnIds do
        if content:spawnMember(state, area, director, spawnIds[i], key, elapsed) == nil then
            return false
        end
    end

    return true
end

local function ejectOwner(player)
    getWorldManager():changeZone(player, nil, 0, 15, publicEject.x, publicEject.y, publicEject.z, publicEject.rot, publicEject.zoneId)
end

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        quest = starterPlayer:getQuest(bahamut.quest.class.marauder.BLOODY_BAPTISM),
        tickCount = 0,
        members = {},
        secondWaveSpawned = false,
        defeatedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    director:addMember(starterPlayer)
    director:addMember(director)
    if not spawnWave(state, contentArea, director, firstWave, 'first', 0) then
        failDuty(state, contentArea, starterPlayer, true)
        return
    end

    director:startContentGroup()
end

-- Knockouts return the player; other failures may eject.
failDuty = function(state, area, player, eject)
    -- The phase write comes before the unbind line, the pinned order.
    area:setQuestPhase(exc200QuestActorId, retryPhase)
    content:finishRun(state, area, player)
    if eject then
        ejectOwner(player)
    end
end

-- Calibration, not retail: the sibling duties' bind line, then a one-group objective.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.TOWER_LEMMING, #firstWave },
}

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    if not content:questHeld(state) then
        -- Releases the owner without a phase write, which would land on the replacement run.
        content:finishRun(state, area, starterPlayer)
        ejectOwner(starterPlayer)
        return
    end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A retail knockout releases the duty. Once the win is out, the quest owns the close.
    if state.winSignalledAt == nil and starterPlayer:isDead() then
        failDuty(state, area, starterPlayer, false)
        return
    end

    -- The limit reads only the tick count: area:getPlayers() skips a dead player, so a
    -- roster check would let a knockout after the win outlive it.
    if elapsed >= dutyLimitSeconds then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    -- Once the win is out the waiter needs no roster, only the resend.
    if state.winSignalledAt ~= nil then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentExc20001.winSignal, elapsed)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local owner = content:firstPlayer(area)
    if owner == nil then
        return
    end

    local live, counts = content:readRoster(state, area:getMobs())
    if not content:markArrivals(state, live, elapsed, spawnArrivalGraceSeconds) then
        failDuty(state, area, starterPlayer, true)
        return
    end

    if elapsed >= engageDelaySeconds then
        content:engageMembers(state, live, owner)
    end

    -- The second wave comes in once the first is down.
    local director = area:getContentDirector()
    if not state.secondWaveSpawned and director ~= nil and not content:anyPending(state) and (counts.first or 0) == 0 then
        state.secondWaveSpawned = true
        if not spawnWave(state, area, director, secondWave, 'second', elapsed) then
            failDuty(state, area, starterPlayer, true)
        end

        return
    end

    if not state.secondWaveSpawned or content:anyPending(state) or (counts.second or 0) > 0 then
        return
    end

    state.defeatedAt = state.defeatedAt or elapsed
    if elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentExc20001.winSignal, elapsed)
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and state.done then return end

    -- The native abort has already cleared the session's parked waits.
    -- An owner now in a newer area keeps the session state, so this one finishes on the update path.
    if content:ownerPresent(player, contentArea) then
        if content:questHeld(state) then
            failDuty(state, contentArea, player, true)
        else
            -- Releases the owner without a phase write, which would land on the replacement run.
            content:finishRun(state, contentArea, player)
            ejectOwner(player)
        end
    elseif player:getPrivateArea() == nil then
        content:finishWithoutOwner(player, contentArea)
    end
end

return content
