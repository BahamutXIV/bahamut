-----------------------------------
-- Content: SimpleContentMan30803
-- Quest: Lord Errant phase 15, zone 240
-- Wiki: https://bahamut.miraheze.org/wiki/Lord_Errant
-- The Bowl of Embers after the ritual: subdue or parley with the tempered captives, then defeat the Amalj'aa party.
-----------------------------------

local contentName = 'SimpleContentMan30803'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.mainScenario.LORD_ERRANT
local man308QuestActorId = bahamut.actorId.QUEST_MASK + questId
-- Raised once CaptivesStopped is set, so the parked waiter re-parks on the win. The content never transitions Prog.
local captivesStoppedSignal = 'man308CaptivesStopped'

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
-- The 30-minute clock belongs to the Amalj'aa wave and starts at its objective; the captive phase
-- has no clock (5bcdxpR9cIs 00:17:33 to 00:17:38, FKfZzY_V99o 00:10:20 to 00:10:25).
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- worldMaster row 25019 "There [is/are] [$E8(1)] [second/seconds] remaining.", which the message enum does not pin.
local secondsRemainingMessageId = 25019
-- Failure restores the bowl journal phase; the quest definition returns the Prog to the captive phase.
local retryPhase = 15
-- Retail: the first enemy action lands 5 s after the objective (5bcdxpR9cIs 00:17:38, BaY6LiLrvWw 00:05:49).
local engageDelaySeconds = 5
-- Sibling-duty calibration for the 20, 10 and 5 minute reminders.
local reminders =
{
    { bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes, at = engageDelaySeconds },
    { bahamut.gameMessage.TIME_REMAINING, 20,               at = dutyLimitSeconds - 20 * 60 },
    { bahamut.gameMessage.TIME_REMAINING, 10,               at = dutyLimitSeconds - 10 * 60 },
    { bahamut.gameMessage.TIME_REMAINING, 5,                at = dutyLimitSeconds - 5 * 60 },
    { secondsRemainingMessageId,          30,               at = dutyLimitSeconds - 30 },
}
-- Retail starts the Ifrit scene 20 to 38 s after the last kill (5bcdxpR9cIs 00:19:20 to 00:19:50, BaY6LiLrvWw 00:07:24).
local settleDelaySeconds = 25

-- MINIMUM_HP_LOCK makes a captive withdraw without dying (5bcdxpR9cIs 00:10:56).
local floorHp = 1
-- Sibling-duty calibration: engagement radius and companion leash.
local assistRange = 15.0
local assistLeash = 20.0
-- Together We Stand follower calibration.
local companionLeadDistance = 5.0
-- A running player covers 6.8 yalms per 1 s tick.
local runSpeed = 6.8
local runStep = runSpeed * tickSeconds

-- worldMaster row 51002 "The tempered captive has lost the will to fight." takes the name and a count of 1.
local willToFightMessageId = 51002
-- worldMaster row 51003 renders "Defeat the enemy group!" unless $E8(2) == 1 (xivl-client-data:manifests/tables.json worldMaster.csv row 51003).
local enemyGroupCount = 2

-- The public southwest approach (calibration near quest_marker row 11001702).
local publicEject = { x = 1134.053, y = 312.430, z = 830.706, rot = -1.649 }

-- Arena positions are calibrations around the arena center (2534.000, 249.500, 2214.000) with rotations facing it,
-- except the Parley posts, which are measured ground points.
-- Each hostile captive pairs with one named Parley captive and either one settles the pair's flag.
local captives =
{
    {
        id = bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS.TEMPERED_CAPTIVE_1,
        introducedFlag = 'MaidIntroduced',
        settledFlag = 'MaidSettled',
        parley = { classId = bahamut.enpcClass.TEMPERED_LALAFELL_MAID, uniqueId = 'Man308_Tempered_Lalafell_Maid', x = 2524.080, y = 248.197, z = 2219.057, rot = 2.059 },
    },
    {
        id = bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS.TEMPERED_CAPTIVE_2,
        introducedFlag = 'ElezenIntroduced',
        settledFlag = 'ElezenSettled',
        parley = { classId = bahamut.enpcClass.TEMPERED_ELEZEN, uniqueId = 'Man308_Tempered_Elezen', x = 2533.955, y = 249.017, z = 2228.390, rot = -2.284 },
    },
    {
        id = bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS.TEMPERED_CAPTIVE_3,
        introducedFlag = 'MidlanderIntroduced',
        settledFlag = 'MidlanderSettled',
        parley = { classId = bahamut.enpcClass.TEMPERED_MIDLANDER, uniqueId = 'Man308_Tempered_Midlander', x = 2543.923, y = 248.934, z = 2218.967, rot = -1.439 },
    },
}

-- One enemy party: two lancers, an archer and an augur (BaY6LiLrvWw 00:05:59).
local amaljaaWave =
{
    bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS.AMALJAA_LANCER_1,
    bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS.AMALJAA_LANCER_2,
    bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS.AMALJAA_ARCHER_1,
    bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS.AMALJAA_AUGUR_1,
}

local failDuty

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        companionId = nil,
        companionTarget = nil,
        -- spawnBattleNpcById exposes only actorId and movement/state methods.
        captiveById = {},
        waveById = {},
        withdrawnAt = {},
        pairHandled = {},
        subduedCount = 0,
        captivesSignalledAt = nil,
        waveStartedAt = nil,
        waveEngaged = false,
        settledAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    -- RitualSeen is kept: a relaunch after a failure skips the ritual scenes.
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        for _, entry in ipairs(captives) do
            definition:setFlag(starterPlayer, entry.introducedFlag, false)
            definition:setFlag(starterPlayer, entry.settledFlag, false)
        end

        definition:setFlag(starterPlayer, 'ParleyUnlockShown', false)
        definition:setFlag(starterPlayer, 'ParleyWinSeen', false)
        definition:setFlag(starterPlayer, 'CaptivesStopped', false)
        local activeQuest = starterPlayer:getQuest(questId)
        if activeQuest ~= nil then
            activeQuest:setCounter(definition.counters.captivesSubdued, 0)
        end
    end

    -- Content battle NPCs spawn with no behavior flags and the sight pass needs an ambient owner,
    -- so the captives stand until struck (opa2XtyvUOA 00:07:59 to 00:08:54).
    local mobs = {}
    for _, entry in ipairs(captives) do
        local mob = getWorldManager().spawnBattleNpcById(entry.id, contentArea)
        if mob ~= nil then
            state.captiveById[mob.actorId] = entry
            mob:changeState(bahamut.actorState.ACTIVE)
            mob:setMod(bahamut.modifier.MINIMUM_HP_LOCK, floorHp)
            mobs[#mobs + 1] = mob
        end
    end

    -- No binding removes a content ENpc, so a settled named captive keeps standing.
    local crowd = {}
    for _, entry in ipairs(captives) do
        local post = entry.parley
        local handle = contentArea:spawnActor(post.classId, post.uniqueId, post.x, post.y, post.z, post.rot, 0)
        if handle ~= nil then
            crowd[#crowd + 1] = handle
        end
    end

    local companion = getWorldManager().spawnBattleNpcById(
        bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS.PATH_COMPANION_1, contentArea,
        starterPlayer:getSNpcActorClassId(), starterPlayer:getSNpcNickname())
    if companion == nil then
        failDuty(state, contentArea, starterPlayer, true)
        return
    end

    companion:changeState(bahamut.actorState.PASSIVE)
    companion:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    -- The player has no HP lock; a knockout fails the duty.
    state.companionId = companion.actorId
    starterPlayer.currentParty:addMember(companion.actorId)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(companion)
    for i = 1, #crowd do
        director:addMember(crowd[i])
    end

    for i = 1, #mobs do
        director:addMember(mobs[i])
    end

    director:startContentGroup()
end

-- Knockouts return the player; other failures may eject.
failDuty = function(state, area, player, eject)
    -- The phase write comes before the unbind line, the pinned order.
    area:setQuestPhase(man308QuestActorId, retryPhase)
    content:finishRun(state, area, player, eject and publicEject or nil)
end

-- The retail entry order after the transfer's own 34108 (5bcdxpR9cIs 00:10:16 to 00:10:31); no clock line.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_STOP_TEMPERED_CAPTIVES },
}

local function setSubduedCounter(definition, player, count)
    local activeQuest = player:getQuest(questId)
    if activeQuest ~= nil then
        activeQuest:setCounter(definition.counters.captivesSubdued, count)
    end
end

local function withdrawCaptive(state, area, definition, player, owner, mob, entry, elapsed)
    local count = state.subduedCount + 1
    state.subduedCount = count
    state.withdrawnAt[mob.actorId] = elapsed
    state.pairHandled[entry.settledFlag] = true
    content:sendLine(area, willToFightMessageId, bahamut.displayName.TEMPERED_CAPTIVE, 1)
    -- Retail prints the claim-release line as the captive gives up (BaY6LiLrvWw 00:05:25).
    content:sendLine(area, bahamut.gameMessage.M32_TARGET_WILL_DISENGAGED_20_SECONDS)
    mob:clearEnmity()
    mob:setAttackable(false)
    if owner.target == mob.actorId then
        player:disengage()
    end

    setSubduedCounter(definition, player, count)
    definition:setFlag(player, entry.settledFlag, true)
end

-- Withdraw once at the floor; a pair the Parley already settled is left alone.
local function runWithdrawals(state, area, definition, player, owner, mobs, elapsed)
    for i = 1, #mobs do
        local mob = mobs[i]
        local entry = mob ~= nil and state.captiveById[mob.actorId] or nil
        if entry ~= nil and state.withdrawnAt[mob.actorId] == nil
            and not definition:getFlag(player, entry.settledFlag)
            and bahamut.utils.hasLivePosition(mob) and mob:getHP() <= floorHp then
            withdrawCaptive(state, area, definition, player, owner, mob, entry, elapsed)
        end
    end
end

-- A Parley win removes the paired hostile with no line (FKfZzY_V99o 00:04:30).
local function runParleySettlements(state, definition, player, mobs, elapsed)
    for _, entry in ipairs(captives) do
        if not state.pairHandled[entry.settledFlag] and definition:getFlag(player, entry.settledFlag) then
            state.pairHandled[entry.settledFlag] = true
            for i = 1, #mobs do
                local mob = mobs[i]
                if mob ~= nil and state.captiveById[mob.actorId] == entry and state.withdrawnAt[mob.actorId] == nil then
                    state.withdrawnAt[mob.actorId] = elapsed
                    getWorldManager():despawnActor(mob.actorId)
                end
            end
        end
    end
end

-- The flag ends the captive phase for the quest routes; the tick signals the waiter after it.
local function runCaptivesStopped(definition, player)
    for _, entry in ipairs(captives) do
        if not definition:getFlag(player, entry.settledFlag) then
            return
        end
    end

    definition:setFlag(player, 'CaptivesStopped', true)
end

-- The objective opens the wave; the clock line follows with the first enemy action
-- (5bcdxpR9cIs 00:17:33 and 00:17:38, BaY6LiLrvWw 00:05:39 and 00:05:49).
local function startAmaljaaWave(state, area, elapsed)
    state.waveStartedAt = elapsed
    local contentDirector = area:getContentDirector()
    for _, spawnId in ipairs(amaljaaWave) do
        local mob = getWorldManager().spawnBattleNpcById(spawnId, area)
        if mob ~= nil then
            state.waveById[mob.actorId] = true
            mob:changeState(bahamut.actorState.ACTIVE)
            if contentDirector ~= nil then
                contentDirector:addMember(mob)
            end
        end
    end

    content:sendLine(area, bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.AMALJAA_LANCER, enemyGroupCount)
end

-- A content mob never aggroes on its own, so the wave is sent at the player by hand.
local function runWaveEngage(state, owner, mobs, waveElapsed)
    if state.waveEngaged or waveElapsed < engageDelaySeconds then
        return
    end

    state.waveEngaged = true
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob ~= nil and state.waveById[mob.actorId] then
            bahamut.ally.engageTarget(mob, owner)
        end
    end
end

-- A defeated roster member drops out of area:getMobs(); the engage gate keeps a late spawn from reading as a win.
local function runWaveWin(state, mobs, elapsed)
    if not state.waveEngaged then
        return
    end

    for i = 1, #mobs do
        local mob = mobs[i]
        if mob ~= nil and state.waveById[mob.actorId] then
            state.settledAt = nil
            return
        end
    end

    state.settledAt = state.settledAt or elapsed
    if elapsed - state.settledAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentMan30803.winSignal, elapsed)
    end
end

local function isLiveHostile(state, mob)
    return (state.captiveById[mob.actorId] ~= nil or state.waveById[mob.actorId]) and state.withdrawnAt[mob.actorId] == nil
end

-- She joins the hostile the player attacks, or any hostile engaged near the player, and never
-- targets a named captive.
local assistOptions =
{
    leash = assistLeash,
    range = assistRange,
    ownerTargetFirst = true,
    eligible = function(state, mob, owner)
        return isLiveHostile(state, mob) and (mob:isEngaged() or owner.target == mob.actorId)
    end,
}

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if not state or state.done then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A retail knockout releases the duty; area:getPlayers() skips a dead player.
    if starterPlayer:isDead() then
        failDuty(state, area, starterPlayer, false)
        return
    end

    -- A roster entry carries only positions and the attack target; quest state and disengage use starterPlayer.
    local owner = content:firstPlayer(area)

    if not owner then return end

    local companion = starterPlayer:getActorInInstance(state.companionId)
    if companion == nil or not bahamut.utils.hasLivePosition(companion) or not bahamut.utils.hasLivePosition(owner) then
        -- Pre-apply tick: a content spawn reaches the session on a later tick.
        return
    end

    -- The waiter plays the ritual scenes first; the duty lines wait for RitualSeen. A flag read asserts
    -- without the quest, and the Prog is 25 for the whole live run.
    local definition = Quest.getByQuestId(questId)
    if definition == nil then return end

    if definition:getProg(starterPlayer) ~= 25 or not definition:getFlag(starterPlayer, 'RitualSeen') then
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local mobs = area:getMobs()
    if not definition:getFlag(starterPlayer, 'CaptivesStopped') then
        runWithdrawals(state, area, definition, starterPlayer, owner, mobs, elapsed)
        runParleySettlements(state, definition, starterPlayer, mobs, elapsed)
        runCaptivesStopped(definition, starterPlayer)
    elseif state.waveStartedAt == nil then
        startAmaljaaWave(state, area, elapsed)
    else
        local waveElapsed = elapsed - state.waveStartedAt
        if waveElapsed >= dutyLimitSeconds then
            failDuty(state, area, starterPlayer, true)
            return
        end

        content:sendReminders(state, area, waveElapsed, reminders)
        runWaveEngage(state, owner, mobs, waveElapsed)
        runWaveWin(state, mobs, elapsed)
    end

    -- The signal follows the flag write and repeats until the waiter leaves the duty.
    if definition:getFlag(starterPlayer, 'CaptivesStopped') then
        content:raiseWithResend(state, 'captivesSignalledAt', captivesStoppedSignal, elapsed)
    end

    bahamut.ally.assist(state, companion, owner, mobs, assistOptions)
    -- Do not override the engine chase while the companion is engaged.
    if state.companionTarget == nil and not companion:isEngaged() then
        bahamut.ally.follow(companion, owner, companionLeadDistance, runStep)
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and not state.done then
        failDuty(state, contentArea, player, true)
    end
end

return content
