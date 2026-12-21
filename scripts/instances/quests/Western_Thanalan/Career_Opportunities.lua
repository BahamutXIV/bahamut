-----------------------------------
-- Content: SimpleContentCom0u101
-- Quest: Career Opportunities phase 1, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/Career_Opportunities
-- Urianger's trial in Western Thanalan: defeat the anole familiar.
-----------------------------------

local contentName = 'SimpleContentCom0u101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local com0u1QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.grandCompany.immortalFlames.CAREER_OPPORTUNITIES

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60

-- Failure restores Urianger's journal phase; Prog stays at the trial step.
local retryPhase = 1
-- Calibration, not retail: the familiar holds briefly after the entry lines.
local engageDelaySeconds = 3
-- Calibration, not retail: the aftermath scene follows the kill after a short pause.
local settleDelaySeconds = 2

-- Urianger's post, where the trial was entered.
local publicEject = { x = -1722.310, y = 56.414, z = 102.220, rot = -0.732 }

local failDuty

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        familiarId = nil,
        familiarSeen = false,
        engaged = false,
        defeatedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    local familiar = content:spawnActive(contentArea, bahamut.battleNpcSpawn.WESTERN_THANALAN.ANOLE_FAMILIAR_1)
    if familiar == nil then
        failDuty(state, contentArea, starterPlayer, true)
        return
    end

    state.familiarId = familiar.actorId

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(familiar)
    director:startContentGroup()
end

-- Knockouts return the player; other failures may eject.
failDuty = function(state, area, player, eject)
    -- The phase write comes before the unbind line, the pinned order.
    area:setQuestPhase(com0u1QuestActorId, retryPhase)
    content:finishRun(state, area, player, eject and publicEject or nil)
end

-- Calibration, not retail: the sibling duties' bind line, then a one-target objective.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.ANOLE_FAMILIAR, 1 },
    -- The timer line follows the bind line on entry (dngkKzaT2H8 08:12, wjXb_fKahyU 02:41).
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes },
}

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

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

    content:sendEntryLines(state, area, elapsed, entryLines)
    content:sendReminders(state, area, elapsed)

    local familiar = content:findMob(area:getMobs(), state.familiarId)
    if familiar ~= nil then
        state.familiarSeen = true
        -- A content mob never aggroes on its own, so it is sent at the player by hand.
        if not state.engaged and elapsed >= engageDelaySeconds then
            local owner = content:firstPlayer(area)
            if owner then
                state.engaged = true
                bahamut.ally.engageTarget(familiar, owner)
                -- The engage line follows the familiar's charge (wjXb_fKahyU 02:46, dngkKzaT2H8 08:32).
                area:sendGameMessageLocalizedDisplayName(
                    getWorldMaster().actorId, bahamut.gameMessage.MOB_ENGAGED, bahamut.messageType.SYSTEM,
                    bahamut.displayName.ANOLE_FAMILIAR)
            end
        end

        return
    end

    -- A defeated roster member drops out of area:getMobs(); a spawn not yet
    -- applied has never been seen, so it cannot read as a win.
    if not state.familiarSeen then
        return
    end

    state.defeatedAt = state.defeatedAt or elapsed
    if elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentCom0u101.winSignal, elapsed)
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and state.done then return end

    -- The native abort has already cleared the session's parked waits.
    if content:ownerPresent(player, contentArea) then
        failDuty(state, contentArea, player, true)
    else
        content:finishWithoutOwner(player, contentArea)
    end
end

return content
