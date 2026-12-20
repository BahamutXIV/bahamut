-----------------------------------
-- Content: SimpleContentThm20001
-- Quest: The Big Payback phase 5, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/The_Big_Payback
-- Vengeance on the herd: five nannygoats, the death-marked billygoat, then the enraged nannygoat.
-----------------------------------

local contentName = 'SimpleContentThm20001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local thm200QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.class.thaumaturge.THE_BIG_PAYBACK

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Failure restores the vengeance trigger's journal phase; Prog stays at the duty step.
local retryPhase = 5
-- Calibration, not retail: the herd holds briefly after the entry lines.
local engageDelaySeconds = 3
-- Calibration, not retail: the win follows the last kill after a short pause.
local settleDelaySeconds = 2
-- A spawn that never reaches the roster inside this window fails the duty.
local spawnArrivalGraceSeconds = 10

-- Past the vengeance trigger's push circle, so a retry is not entered at once.
local publicEject = { x = -1229.530, y = 57.000, z = -298.290, rot = 3.142 }

local nannygoatSpawns =
{
    bahamut.battleNpcSpawn.WESTERN_THANALAN.NANNYGOAT_1,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.NANNYGOAT_2,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.NANNYGOAT_3,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.NANNYGOAT_4,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.NANNYGOAT_5,
}
local billygoatSpawn = bahamut.battleNpcSpawn.WESTERN_THANALAN.DEATH_MARKED_BILLYGOAT_1
local enragedSpawn = bahamut.battleNpcSpawn.WESTERN_THANALAN.ENRAGED_NANNYGOAT_1

-- The billygoat joins when this many nannygoats remain.
local billygoatAtRemaining = 1

local failDuty

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        quest = starterPlayer:getQuest(bahamut.quest.class.thaumaturge.THE_BIG_PAYBACK),
        tickCount = 0,
        members = {},
        billygoatSpawned = false,
        enragedSpawned = false,
        hornGiven = false,
        defeatedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    director:addMember(starterPlayer)
    director:addMember(director)
    for i = 1, #nannygoatSpawns do
        if content:spawnMember(state, contentArea, director, nannygoatSpawns[i], 'nannygoat', 0) == nil then
            failDuty(state, contentArea, starterPlayer, true)
            return
        end
    end

    director:startContentGroup()
end

-- Knockouts return the player; other failures may eject.
failDuty = function(state, area, player, eject)
    -- The phase write comes before the unbind line, the pinned order.
    area:setQuestPhase(thm200QuestActorId, retryPhase)
    content:finishRun(state, area, player, eject and publicEject or nil)
end

-- Calibration, not retail: the sibling duties' bind line, then a one-group objective.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.NANNYGOAT, #nannygoatSpawns },
}

-- The horn is a quest proof granted at the billygoat's defeat, once.
local function grantHorn(state, player)
    if state.hornGiven then
        return
    end

    if bahamut.questItems.has(player, bahamut.item.TWISTED_ALDGOAT_HORN) or
        bahamut.questItems.giveKeyItem(player, bahamut.item.TWISTED_ALDGOAT_HORN) then
        state.hornGiven = true
    end
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    if not content:questHeld(state) then
        -- Releases the owner without a phase write, which would land on the replacement run.
        content:finishRun(state, area, starterPlayer, publicEject)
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
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentThm20001.winSignal, elapsed)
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

    local director = area:getContentDirector()
    if director ~= nil then
        -- The billygoat joins once the herd is down to its last goat.
        if not state.billygoatSpawned and not content:anyPending(state) and
            (counts.nannygoat or 0) <= billygoatAtRemaining then
            state.billygoatSpawned = true
            if content:spawnMember(state, area, director, billygoatSpawn, 'billygoat', elapsed) == nil then
                failDuty(state, area, starterPlayer, true)
                return
            end
        end

        if state.billygoatSpawned and (counts.billygoat or 0) == 0 and not content:anyPending(state) then
            grantHorn(state, starterPlayer)
        end

        -- The enraged nannygoat follows once the herd and the billygoat are gone.
        if state.billygoatSpawned and not state.enragedSpawned and
            (counts.nannygoat or 0) == 0 and (counts.billygoat or 0) == 0 and not content:anyPending(state) then
            state.enragedSpawned = true
            if content:spawnMember(state, area, director, enragedSpawn, 'enraged', elapsed) == nil then
                failDuty(state, area, starterPlayer, true)
                return
            end
        end
    end

    if not state.enragedSpawned or (counts.enraged or 0) > 0 or content:anyPending(state) then
        return
    end

    -- The enraged nannygoat has been seen and is gone, and the key proof is held.
    if not state.hornGiven then
        grantHorn(state, starterPlayer)
        if not state.hornGiven then
            return
        end
    end

    state.defeatedAt = state.defeatedAt or elapsed
    if elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentThm20001.winSignal, elapsed)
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
            content:finishRun(state, contentArea, player, publicEject)
        end
    elseif player:getPrivateArea() == nil then
        content:finishWithoutOwner(player, contentArea)
    end
end

return content
