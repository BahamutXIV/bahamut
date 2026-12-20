-----------------------------------
-- Content: SimpleContentMan2l001
-- Quest: Never the Twain Shall Meet phase 20, zone 192
-- Wiki: https://bahamut.miraheze.org/wiki/Never_the_Twain_Shall_Meet
-- Emerick and Merodaulyn duel on the open top deck; the survivor selects the
-- following scene.
-- Video cUca7QQpeBY 00:05:44-00:07:37 places the retail duel on that deck.
-----------------------------------

local contentName = 'SimpleContentMan2l001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local tickSeconds = 1.0
local duelLimitMinutes = 30
local duelLimitSeconds = duelLimitMinutes * 60
local afterWinGraceSeconds = 15 * 60
-- The duelists stood idle until the player engaged, 25 s in jyB1iuB-Bkw and 10
-- s in cUca7QQpeBY; no capture waits longer.
local idleStartSeconds = 60

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        bannerShown = false,
        bannerTick = nil,
        fightStarted = false,
        emerickId = nil,
        merodaulynId = nil,
        engagedAnnounced = {},
        wonAtTick = nil,
    }
    content:begin(contentArea, state)

    local emerick = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.RHOTANO_SEA.EMERICK_1, contentArea)
    local merodaulyn = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.RHOTANO_SEA.MERODAULYN_1, contentArea)
    state.emerickId = emerick.actorId
    state.merodaulynId = merodaulyn.actorId

    emerick:changeState(2)
    merodaulyn:changeState(2)

    -- The player cannot fall in this engine; the floor keeps a losing player
    -- standing while the duel resolves.
    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(emerick)
    director:addMember(merodaulyn)
end

local function failDuel(state, area, starterPlayer)
    state.done = true
    state.wonAtTick = nil
    content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    starterPlayer:setHP(starterPlayer:getMaxHP())
    area:contentFinished()
    getWorldManager():changeZone(starterPlayer, 'PrivateAreaMasterPast', 0, 15, 1821.675, 10.352, 1814.964, 2.288, bahamut.zone.RHOTANO_SEA)
end

-- Record the survivor before signalling the waiter; it selects the next scene.
-- The choice is 1 for Emerick and 2 for Merodaulyn.
local function finishDuel(state, owner, starterPlayer, survivor)
    survivor:changeState(0)
    owner:setHP(owner:getMaxHP())
    local winner = (survivor.actorId == state.emerickId) and 1 or 2
    -- A reloaded quest tree can leave the definition unregistered for a tick,
    -- and the waiter then falls back to Merodaulyn rather than the duel hanging.
    local definition = Quest.getByQuestId(bahamut.quest.mainScenario.NEVER_THE_TWAIN_SHALL_MEET)
    if definition ~= nil then
        definition:setCharVar(starterPlayer, 'DuelWinner', winner)
    end

    state.done = true
    state.wonAtTick = state.tickCount
    sendSignal('duelFought')
end

-- Retail prints exactly one "<name> is engaged." line, naming the duelist the
-- player fights; the duelists' mutual engage announces nothing.
local function announceEngaged(state, area, owner, worldMasterId)
    if not owner:isEngaged() or owner.target == nil or state.engagedAnnounced[owner.target] then
        return
    end

    local displayName = nil
    if owner.target == state.emerickId then
        displayName = bahamut.displayName.EMERICK
    elseif owner.target == state.merodaulynId then
        displayName = bahamut.displayName.MERODAULYN
    end

    if displayName == nil then
        return
    end

    state.engagedAnnounced[owner.target] = true
    area:sendGameMessageLocalizedDisplayName(
        worldMasterId, bahamut.gameMessage.MOB_ENGAGED, bahamut.messageType.SYSTEM, displayName)
end

-- The fight opens on the duelist the player attacked: the other engages the
-- attacked one and the attacked one engages back, once.
local function startFight(state, attacked, other)
    bahamut.ally.engageTarget(other, attacked)
    bahamut.ally.engageTarget(attacked, other)
    state.fightStarted = true
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local owner = content:firstPlayer(area)
    local mobs = area:getMobs()

    if not owner then return end

    local state = content:runOf(area)
    if not state then return end

    local worldMasterId = getWorldMaster().actorId

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    if state.done then
        if state.wonAtTick ~= nil and (state.tickCount - state.wonAtTick) * tickSeconds >= afterWinGraceSeconds then
            failDuel(state, area, starterPlayer)
        end

        return
    end

    if elapsed >= duelLimitSeconds then
        failDuel(state, area, starterPlayer)
        return
    end

    -- No capture reaches 10 minutes, so the reminder thresholds are calibration.
    content:sendReminders(state, area, elapsed)

    local emerick = nil
    local merodaulyn = nil
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob then
            if mob.actorId == state.emerickId then
                emerick = mob
            elseif mob.actorId == state.merodaulynId then
                merodaulyn = mob
            end
        end
    end

    -- First-sighting latch: the banner is the last system line before combat
    -- in both retail captures, so nothing else goes out on this tick.
    if not state.bannerShown then
        if emerick == nil or merodaulyn == nil then
            return
        end

        state.bannerShown = true
        state.bannerTick = state.tickCount
        content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
        return
    end

    if emerick ~= nil and merodaulyn ~= nil then
        if not state.fightStarted then
            if owner:isEngaged() and owner.target == emerick.actorId then
                startFight(state, emerick, merodaulyn)
            elseif owner:isEngaged() and owner.target == merodaulyn.actorId then
                startFight(state, merodaulyn, emerick)
            elseif (state.tickCount - state.bannerTick) * tickSeconds >= idleStartSeconds then
                startFight(state, emerick, merodaulyn)
            end
        else
            -- The 30-point enmity seed decays by 1 a second, so re-seed a duelist that dropped out.
            if not emerick:isEngaged() then
                bahamut.ally.engageTarget(emerick, merodaulyn)
            end

            if not merodaulyn:isEngaged() then
                bahamut.ally.engageTarget(merodaulyn, emerick)
            end
        end
    end

    announceEngaged(state, area, owner, worldMasterId)

    if emerick == nil and merodaulyn == nil then
        failDuel(state, area, starterPlayer)
        return
    end

    if emerick == nil or merodaulyn == nil then
        finishDuel(state, owner, starterPlayer, emerick or merodaulyn)
        return
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and not state.done then
        failDuel(state, contentArea, player)
    end
end

return content
