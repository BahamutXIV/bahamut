-----------------------------------
-- Content: SimpleContentMan0u101
-- Quest: Court in the Sands phase 15, zone 209
-- Wiki: https://bahamut.miraheze.org/wiki/Court_in_the_Sands
-- Man0u1 SEQ_015 Coliseum first-round match: a 1v1 vs the Tourney Gladiator
-- that cannot be won (Mirke Loremonger: "There is no way to win."). Both
-- combatants carry the tutorial-style MinimumHpLock floor; the player being
-- pinned there, or the round timing out, both complete the duty the same
-- way a real KO would -- there is no win path and no separate fail flow.
-----------------------------------

local contentName = 'SimpleContentMan0u101'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local textBoundByDuty = bahamut.gameMessage.BOUND_BY_DUTY -- "You are now bound by duty."

local tickSeconds = 1.0
-- No timer line was OCR'd on either retail capture. The five-minute timeout is
-- server calibration, not retail-derived.
local roundLimitMinutes = 5
local roundLimitSeconds = roundLimitMinutes * 60 -- 5 minutes

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        bannerShown = false,
        gladiatorId = nil,
    }
    content:begin(contentArea, state)

    local gladiator = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.ULDAH_209.TOURNEY_GLADIATOR_1, contentArea)
    state.gladiatorId = gladiator.actorId

    -- Hostile battle stance; immortal (retail: "the gladiator is immortal,
    -- you will lose").
    gladiator:changeState(2)
    gladiator:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)

    -- The player's no-die floor -- pinned there is the loss condition below.
    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(gladiator)
end

-- The completion action, shared by the pinned-loss/timeout path and the
-- gladiator-gone fallback. gladiator is nil in the fallback, so there is
-- nothing left to pacify.
local function finishRound(state, owner, starterPlayer, gladiator)
    if state.done then
        return
    end

    state.done = true
    if gladiator then
        -- Pacify the gladiator in the completion tick -- his swings must
        -- stop before the quest script's post-match cutscene kicks.
        gladiator:changeState(0)
    end

    -- Retail revives the loser for the post-match scene ("Otto is
    -- defeated." then straight to Greinfarr, no weakness). Restore
    -- before the 1-HP pin would otherwise persist into open-world
    -- zone 170 later in the quest.
    owner:setHP(owner:getMaxHP())
    -- Retail renders "<Name> is defeated." through the client's own KO
    -- machinery, which this pinned loss never triggers; player names
    -- have no static display-sheet id for sendGameMessageLocalizedDisplayName,
    -- so the literal fallback carries the action.
    starterPlayer:sendMessage(bahamut.messageType.SYSTEM, '', 'You are defeated.')
    sendSignal('coliseumFought')
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local owner = content:firstPlayer(area)
    local mobs = area:getMobs()

    if not owner then return end

    local state = content:runOf(area)
    if not state or state.done then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    local gladiator = nil
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob and mob.actorId == state.gladiatorId then
            gladiator = mob
        end
    end

    if not gladiator then
        -- Gone from the roster mid-match (killed despite the MinimumHpLock
        -- floor): without this the lookup fails every tick and the round
        -- never completes, so treat it as the loss.
        if state.bannerShown then
            finishRound(state, owner, starterPlayer, nil)
        end

        return
    end

    -- First-sighting latch: the duty banner, then the gladiator opens on
    -- the player (retail: he engages immediately -- the match starts the
    -- moment the sands load).
    if not state.bannerShown then
        state.bannerShown = true
        content:sendLine(area, textBoundByDuty)
    end

    if not gladiator:isEngaged() then
        bahamut.ally.engageTarget(gladiator, owner)
    end

    -- The loss: the player pinned at the MinimumHpLock floor, or the round
    -- expiring. Either way the retail defeat line fires and hands the
    -- completion action back to the quest script (waitForSignal("coliseumFought")).
    if owner:getHP() <= 1 or elapsed >= roundLimitSeconds then
        finishRound(state, owner, starterPlayer, gladiator)
        return
    end
end

-- Leave-duty teardown: retail offers no abandon mid-match, but the command
-- surface can still fire it -- treat it as the loss (the fight cannot be
-- failed harder than losing).
function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state == nil then
        return
    end

    if state.done then
        return
    end

    state.done = true
    sendSignal('coliseumFought')
end

return content
