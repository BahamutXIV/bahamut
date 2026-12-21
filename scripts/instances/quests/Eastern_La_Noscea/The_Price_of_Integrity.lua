-----------------------------------
-- Content: SimpleContentCom0l101
-- Quest: The Price of Integrity phase 1, zone 130
-- Wiki: https://bahamut.miraheze.org/wiki/The_Price_of_Integrity
-- Urianger's trial east of Wineport: defeat the peiste familiar.
-----------------------------------

local contentName = 'SimpleContentCom0l101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local com0l1QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.grandCompany.maelstrom.THE_PRICE_OF_INTEGRITY

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- The log order is objective -> bound -> timer about 4 s later (rOzK4sWzgkM 0:46-0:49, 4eudYGXNGGA 5:15-5:19, SHQbmJv_c54 6:51-6:55).
local timerLineSeconds = 4

-- Failure restores Urianger's journal phase; Prog stays at the trial step.
local retryPhase = 1
-- Retail familiars open on their own 3 to 13 s after load in some runs (w3G1mj27QzA, x0Ws90msjRU,
-- UZ0mR7F958I, SHQbmJv_c54) and wait for the first hit in others (rOzK4sWzgkM, fPc-__FywKU,
-- 4eudYGXNGGA). The delay.
local engageDelaySeconds = 3
-- Retail fades to the aftermath 6 to 10 s after the kill (rOzK4sWzgkM 1:17-1:27, UZ0mR7F958I 12:10-12:17,
-- SHQbmJv_c54 7:22-7:31). The delay within that range.
local settleDelaySeconds = 7

-- The trigger's post, where the trial was entered.
local publicEject = { x = 1528.580, y = 60.753, z = -1258.280, rot = 2.474 }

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

    local familiar = content:spawnActive(contentArea, bahamut.battleNpcSpawn.EASTERN_LA_NOSCEA.PEISTE_FAMILIAR_1)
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
    area:setQuestPhase(com0l1QuestActorId, retryPhase)
    content:finishRun(state, area, player, eject and publicEject or nil)
end

-- The native zone-in already sends 'You have entered an instance.'
local entryLines =
{
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.PEISTE_FAMILIAR, 1 },
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes,                    at = timerLineSeconds },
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
    -- The aftermath outlasts the win signal, so a won duty stops counting down.
    if state.winSignalledAt == nil then
        content:sendReminders(state, area, elapsed)
    end

    local familiar = content:findMob(area:getMobs(), state.familiarId)
    if familiar ~= nil then
        state.familiarSeen = true
        -- A content mob never aggroes on its own, so it is sent at the player by hand.
        if not state.engaged and elapsed >= engageDelaySeconds then
            local owner = content:firstPlayer(area)

            -- The 1.19 videos print no engage line (rOzK4sWzgkM 1:17, SHQbmJv_c54 7:22, UZ0mR7F958I 12:11); only the 1.18 ones do.
            if owner then
                state.engaged = true
                bahamut.ally.engageTarget(familiar, owner)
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
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentCom0l101.winSignal, elapsed)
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
