-----------------------------------
-- Content: SimpleContentThm30601
-- Quest: Law and the Order phase 10, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/Law_and_the_Order
-- The Overweening Thaumaturge duel at the wreck site: bring the rival down to a yield.
-----------------------------------

local contentName = 'SimpleContentThm30601'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local thm306QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.class.thaumaturge.LAW_AND_THE_ORDER

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Failure restores the rival's journal phase; Prog stays at the duel step.
local retryPhase = 10
-- Calibration, not retail: the rival holds briefly after the entry lines.
local engageDelaySeconds = 3
-- Calibration, not retail: the yield scene follows the last blow after a short pause.
local settleDelaySeconds = 2
-- MINIMUM_HP_LOCK is a switch: a would-be fatal blow leaves the rival at 1 HP, which is the yield.
local yieldHp = 1
-- A spawn that never reaches the roster inside this window fails the duty.
local spawnArrivalGraceSeconds = 10

-- The wreck site, where the duel was entered; the exit keeps clear of the rival.
local publicEject = { x = -1849.756, y = 24.922, z = -284.174, rot = 0.000 }

local rivalSpawn = bahamut.battleNpcSpawn.WESTERN_THANALAN.OVERWEENING_THAUMATURGE_1

local failDuty

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        quest = starterPlayer:getQuest(bahamut.quest.class.thaumaturge.LAW_AND_THE_ORDER),
        tickCount = 0,
        rivalId = nil,
        rivalSeen = false,
        engaged = false,
        yieldedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    director:addMember(starterPlayer)
    director:addMember(director)
    local rival = content:spawnActive(contentArea, rivalSpawn)
    if rival == nil then
        failDuty(state, contentArea, starterPlayer, true)
        return
    end

    rival:setMod(bahamut.modifier.MINIMUM_HP_LOCK, yieldHp)
    state.rivalId = rival.actorId
    director:addMember(rival)
    director:startContentGroup()
end

-- Knockouts return the player; other failures may eject.
failDuty = function(state, area, player, eject)
    -- The phase write comes before the unbind line, the pinned order.
    area:setQuestPhase(thm306QuestActorId, retryPhase)
    content:finishRun(state, area, player, eject and publicEject or nil)
end

-- Calibration, not retail: the sibling duties' bind line, then a one-target objective.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.OVERWEENING_THAUMATURGE, 1 },
}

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

    -- A retail knockout releases the duty. Once the rival yields, the quest owns the close.
    if state.yieldedAt == nil and starterPlayer:isDead() then
        failDuty(state, area, starterPlayer, false)
        return
    end

    -- The limit reads only the tick count: area:getPlayers() skips a dead player, so a
    -- roster check would let a knockout after the yield outlive it.
    if elapsed >= dutyLimitSeconds then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    -- Once the rival has yielded the win needs no roster or live player, only the settle delay and the resend.
    if state.yieldedAt ~= nil then
        if elapsed - state.yieldedAt >= settleDelaySeconds then
            content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentThm30601.winSignal, elapsed)
        end

        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local owner = content:firstPlayer(area)
    if owner == nil then
        return
    end

    local rival = content:findMob(area:getMobs(), state.rivalId)
    if rival ~= nil then
        state.rivalSeen = true
    elseif not state.rivalSeen then
        -- A spawn not yet applied has never been seen; one that never arrives fails the duty.
        if elapsed >= spawnArrivalGraceSeconds then
            failDuty(state, area, starterPlayer, true)
        end

        return
    end

    -- A content mob never aggroes on its own, so the rival is sent at the player by hand.
    if rival ~= nil and not state.engaged and elapsed >= engageDelaySeconds then
        state.engaged = true
        bahamut.ally.engageTarget(rival, owner)
    end

    -- Standing at the lock's 1 HP, or any other exit from the roster, is the yield; a zero health is unset.
    if rival == nil or (rival:getHP() > 0 and rival:getHP() <= yieldHp) then
        state.yieldedAt = elapsed
        -- The yielded rival must stop fighting while the settle delay and the aftermath run.
        if rival ~= nil then
            rival:clearEnmity()
            rival:setAttackable(false)
        end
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
