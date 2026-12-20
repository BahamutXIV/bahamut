-----------------------------------
-- Content: SimpleContentMan2u001
-- Quest: Calamity Cometh phase 10, zone 170
-- Wiki: https://bahamut.miraheze.org/wiki/Calamity_Cometh
-- Greinfarr holds the line over wounded F'lhaminn while minemites arrive in
-- waves.
-----------------------------------

local contentName = 'SimpleContentMan2u001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local text = bahamut.questText.calamityCometh
local questId = bahamut.quest.mainScenario.CALAMITY_COMETH
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s status-effect tick (src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
local afterWinGraceSeconds = 15 * 60
-- First Mine Dust is 15 s after the banner (jPj5vOPws7Q 00:07:19, 00:07:34).
local firstWaveSeconds = 10
-- Calibrated to the observed 20-30 s mid-fight band (jPj5vOPws7Q 00:08:09-00:08:29;
-- ADOp43fayxY 00:03:41-00:04:06).
local waveIntervalSeconds = 22
-- Calibrated cap of two: the wiki says "one or two" and TUqhCYBzF1I 00:05:18 shows plural HUD text.
local liveCap = 2
-- Twelve is calibrated from four-minute clears: 0g7emNOn0Qk logs 11 and U_IyHqqt0a8 logs 10.
local totalMinemites = 12
-- A slot can enter getMobs() a tick late; an absent entry must not hold the win check.
local spawnArrivalGraceSeconds = 10
-- Calibrated from 52-74 damage hits (jPj5vOPws7Q 00:07:34, TUqhCYBzF1I 00:06:23);
-- NPC-on-NPC autoattack is only 8 base (scripts/actions/auto_attack.lua).
local allyStrikeDamage = 60
local allyStrikeIntervalSeconds = 8
local allyStrikeRangeYalms = 4.0
local greinfarrReachYalms = 15.0
-- Text 174 appears 40 s after the banner (jPj5vOPws7Q 00:07:19, 00:07:59).
local greinfarrBarkSeconds = 40
-- No capture fixes the dust reach or hold duration; both are calibrated here.
local dustLureRangeYalms = 10.0
local dustLureSeconds = 20

-- Client man2u0 rows 176-178 are absent from data/quest_texts.yaml; request layout is unverified.
local textDustNeedsCloseTarget = 176
local textDustNoEffect = 177
local textDustWearsOff = 178

-- Keep one slot per minemite: corpse-despawn reuse can retain the streamed actor id
-- (kCorpseDespawnMs, src/map/map_runtime_internal.h).
local minemiteSlots =
{
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_1,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_2,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_3,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_4,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_5,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_6,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_7,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_8,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_9,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_10,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_11,
    bahamut.battleNpcSpawn.CENTRAL_THANALAN.MINEMITE_12,
}

-- MotionPack 1001/1077 match echo rows 1333/1332 in sql/actor_spawn_locations.sql.
local motionPackDeadOnFront = 1001
local motionPackKneelingDefeated = 1077

-- Bystander poses and coordinates follow retail captures 0g7emNOn0Qk 00:05:44,
-- 00:06:29, 00:06:40 and wil_w0_fld01.xivmesh; neither joins combat.
local flhaminnPost =
{ x = -120.300, y = 215.704, z = -770.100, rot = 1.192, motionPack = motionPackDeadOnFront }
local asciliaPost =
{ x = -120.000, y = 216.016, z = -771.900, rot = -0.360, motionPack = motionPackKneelingDefeated }
local publicEject = { x = -36.571, y = 192.000, z = 19.598, rot = -3.019 }

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        tickCount = 0,
        bannerShown = false,
        bannerTick = nil,
        niellefresneId = nil,
        greinfarrId = nil,
        flhaminnId = nil,
        asciliaId = nil,
        nextSlotIndex = 1,
        pendingTargets = {},
        liveSlots = {},
        spawnedCount = 0,
        killCount = 0,
        nextSpawnSeconds = nil,
        engagedAnnounced = {},
        greinfarrSpoke = false,
        allyStrikeAt = {},
        wonAt = nil,
        lure = nil,
        -- Baseline the request counter so a prior run is not answered again.
        lastLureRequest = nil,
    }
    content:begin(contentArea, state)

    local niellefresne = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.CENTRAL_THANALAN.NIELLE_FRESNE_1, contentArea)
    local greinfarr = getWorldManager().spawnBattleNpcById(bahamut.battleNpcSpawn.CENTRAL_THANALAN.GREINFARR_1, contentArea)
    state.niellefresneId = niellefresne.actorId
    state.greinfarrId = greinfarr.actorId

    -- Greinfarr alone fights; Niellefresne stays passive to avoid the weaponless T-pose.
    greinfarr:changeState(bahamut.actorState.ACTIVE)
    niellefresne:changeState(bahamut.actorState.PASSIVE)

    local flhaminn = contentArea:spawnActor(bahamut.enpcClass.FLHAMINN, 'Flhaminn',
        flhaminnPost.x, flhaminnPost.y, flhaminnPost.z, flhaminnPost.rot, flhaminnPost.motionPack)
    local ascilia = contentArea:spawnActor(bahamut.enpcClass.ASCILIA, 'Ascilia',
        asciliaPost.x, asciliaPost.y, asciliaPost.z, asciliaPost.rot, asciliaPost.motionPack)
    -- Bystanders never join the rosters; their handles support dust refusals.
    state.flhaminnId = flhaminn ~= nil and flhaminn.actorId or nil
    state.asciliaId = ascilia ~= nil and ascilia.actorId or nil

    -- MINIMUM_HP_LOCK keeps the player standing while allies resolve the fight.
    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    starterPlayer.currentParty:addMember(niellefresne.actorId)
    starterPlayer.currentParty:addMember(greinfarr.actorId)

    -- Clear character-state dust/request values so a retry cannot inherit the prior run.
    -- A reloaded quest tree can be unregistered for a tick, so reads may be zero.
    local definition = Quest.getByQuestId(questId)
    if definition ~= nil then
        definition:setCharVar(starterPlayer, 'GoldDust', 0)
        definition:setCharVar(starterPlayer, 'DustLureRequest', 0)
        definition:setCharVar(starterPlayer, 'DustLureTarget', 0)
        state.lastLureRequest = definition:getCharVar(starterPlayer, 'DustLureRequest') or 0
    end

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(niellefresne)
    director:addMember(greinfarr)
    if flhaminn ~= nil then
        director:addMember(flhaminn)
    end

    if ascilia ~= nil then
        director:addMember(ascilia)
    end
end

local function say(area, textId)
    area:sendGameMessage(questActorId, textId, bahamut.messageType.SYSTEM)
end

local function sayDust(area, textId)
    area:sendGameMessage(questActorId, textId, bahamut.messageType.SYSTEM,
        bahamut.item.NIELLEFRESNES_GOLD_DUST)
end

-- Row 177's display-name parameter follows the item id; the layout is unverified.
local function sayDustAt(area, textId, displayNameId)
    area:sendGameMessage(questActorId, textId, bahamut.messageType.SYSTEM,
        bahamut.item.NIELLEFRESNES_GOLD_DUST, displayNameId)
end

-- Journal phase 10 keeps the quest's re-entry talk armed for retry.
local function failDuty(state, area, starterPlayer)
    state.done = true
    state.wonAt = nil
    content:sendLine(area, bahamut.gameMessage.UNBOUND_FROM_DUTY)
    starterPlayer:setHP(starterPlayer:getMaxHP())
    area:contentFinished()
    getWorldManager():changeZone(starterPlayer, nil, 0, 15, publicEject.x, publicEject.y, publicEject.z, publicEject.rot, bahamut.zone.ULDAH)
end

-- The quest's in-duty talk writes this var when it hands the pinch over, and
-- the key item is only spent when the tale closes, so the var is what says the
-- dust is held for this run.
local function hasGoldDust(starterPlayer)
    local definition = Quest.getByQuestId(questId)
    if definition == nil then
        return false
    end

    return (definition:getCharVar(starterPlayer, 'GoldDust') or 0) ~= 0
end

local function hasTalkedToGreinfarr(starterPlayer)
    local definition = Quest.getByQuestId(questId)
    if definition == nil then
        return false
    end

    return (definition:getCharVar(starterPlayer, 'GreinfarrSpoke') or 0) ~= 0
end

-- The wave alternates the player, Greinfarr and Niellefresne, which is why the
-- retail log's first enemy action is Mine Dust on Greinfarr
-- (jPj5vOPws7Q 00:07:34).
local function enmityTargetForWave(waveIndex, owner, niellefresne, greinfarr)
    local step = waveIndex % 3
    if step == 2 then
        return greinfarr or owner
    elseif step == 0 then
        return niellefresne or owner
    end

    return owner
end

local function rosterDisplayName(state, actorId)
    if actorId == state.niellefresneId then
        return bahamut.displayName.NIELLE_FRESNE
    elseif actorId == state.greinfarrId then
        return bahamut.displayName.GREINFARR
    elseif actorId == state.flhaminnId then
        return bahamut.displayName.FLHAMINN
    elseif actorId == state.asciliaId then
        return bahamut.displayName.ASCILIA
    end

    return nil
end

local function spawnNextMinemite(state, area, elapsed)
    local spawnId = minemiteSlots[state.nextSlotIndex]
    if spawnId == nil then
        return
    end

    local minemite = content:spawnActive(area, spawnId)
    if minemite == nil then
        return
    end

    local contentDirector = area:getContentDirector()
    if contentDirector ~= nil then
        contentDirector:addMember(minemite)
    end

    -- MakeContentBattleNpcActorId packs the spawn slot in the low byte
    -- (src/map/actor/script/script_actor_lookup.cpp), so the roster read below
    -- recovers the slot from the actor id.
    state.pendingTargets[minemite.actorId % 256] =
    { actorId = minemite.actorId, spawnedAtSeconds = elapsed, waveIndex = state.nextSlotIndex }
    state.nextSlotIndex = state.nextSlotIndex + 1
    state.spawnedCount = state.spawnedCount + 1
    state.nextSpawnSeconds = elapsed + waveIntervalSeconds
end

-- A content mob never aggroes on its own, so every minemite is walked onto
-- its mark by hand as it reaches the roster.
local function seedArrivedMinemites(state, area, owner, niellefresne, greinfarr, liveMobs, elapsed)
    local worldMasterId = getWorldMaster().actorId
    for slot, pending in pairs(state.pendingTargets) do
        local mob = liveMobs[slot]
        if mob ~= nil and mob.actorId == pending.actorId then
            state.pendingTargets[slot] = nil
            -- The wave index outlives the arrival: an expiring lure hands the
            -- beast back to the target its own wave was seeded on.
            state.liveSlots[slot] = { actorId = mob.actorId, waveIndex = pending.waveIndex }
            bahamut.ally.engageTarget(mob,
                enmityTargetForWave(pending.waveIndex, owner, niellefresne, greinfarr))
            if not state.engagedAnnounced[slot] then
                state.engagedAnnounced[slot] = true
                area:sendGameMessageLocalizedDisplayName(
                    worldMasterId, bahamut.gameMessage.MOB_ENGAGED, bahamut.messageType.SYSTEM,
                    bahamut.displayName.MINEMITE)
            end
        elseif (elapsed - pending.spawnedAtSeconds) >= spawnArrivalGraceSeconds then
            state.pendingTargets[slot] = nil
        end
    end
end

local function announceMinemiteKills(state, area, liveMobs)
    local worldMasterId = getWorldMaster().actorId
    for slot in pairs(state.liveSlots) do
        if liveMobs[slot] == nil then
            state.liveSlots[slot] = nil
            state.killCount = state.killCount + 1
            area:sendGameMessageLocalizedDisplayName(
                worldMasterId, bahamut.gameMessage.MOB_DEFEATED, bahamut.messageType.SYSTEM,
                bahamut.displayName.MINEMITE)
        end
    end
end

-- Character-state requests mirror the client menu; rows 176-178 hold the lure
-- and refusal messages.
local function resolveLureRequest(state, area, starterPlayer, owner, liveMobs, elapsed)
    local definition = Quest.getByQuestId(questId)
    if definition == nil then
        return
    end

    local request = definition:getCharVar(starterPlayer, 'DustLureRequest') or 0
    if state.lastLureRequest == nil then
        state.lastLureRequest = request
        return
    end

    if request == state.lastLureRequest then
        return
    end

    state.lastLureRequest = request
    if not hasGoldDust(starterPlayer) then
        return
    end

    local targetId = definition:getCharVar(starterPlayer, 'DustLureTarget') or 0
    local target = nil
    for _, mob in pairs(liveMobs) do
        if mob.actorId == targetId then
            target = mob
        end
    end

    if target == nil then
        -- One of the four in the fight is the target the dust has no effect
        -- on. No target and anything else read as the close-target refusal.
        local refusedName = rosterDisplayName(state, targetId)
        if refusedName ~= nil then
            sayDustAt(area, textDustNoEffect, refusedName)
        else
            sayDust(area, textDustNeedsCloseTarget)
        end

        return
    end

    if not bahamut.utils.hasLivePosition(target) or not bahamut.utils.hasLivePosition(owner)
        or bahamut.utils.horizontalDistance(target.positionX, target.positionZ,
            owner.positionX, owner.positionZ) > dustLureRangeYalms then
        sayDust(area, textDustNeedsCloseTarget)
        return
    end

    state.lure = { slot = target.actorId % 256, untilSeconds = elapsed + dustLureSeconds }
end

-- Enmity does not decay in this tree, so the lured beast is re-seeded onto the
-- player every tick or Greinfarr's own pull would take it back.
local function holdLure(state, area, owner, niellefresne, greinfarr, liveMobs, elapsed)
    if state.lure == nil then
        return
    end

    local mob = liveMobs[state.lure.slot]
    if mob == nil then
        state.lure = nil
        return
    end

    if elapsed >= state.lure.untilSeconds then
        local live = state.liveSlots[state.lure.slot]
        state.lure = nil
        sayDust(area, textDustWearsOff)
        -- Nothing else hands the enmity back, so the beast returns to the target
        -- its own wave was seeded on.
        if live ~= nil then
            bahamut.ally.engageTarget(mob,
                enmityTargetForWave(live.waveIndex, owner, niellefresne, greinfarr))
        end

        return
    end

    bahamut.ally.engageTarget(mob, owner)
end

-- Mine Dust: the engine's NPC-on-NPC swing is far under the retail figure, so
-- the chip on an ally is scripted. setHP(0) is the kill path; despawnActor removes
-- an owned content monster without a kill, which this strike does not want.
local function strikeAlly(state, ally, liveMobs, elapsed)
    if not bahamut.utils.hasLivePosition(ally) then
        return false
    end

    local inRange = 0
    for _, mob in pairs(liveMobs) do
        if bahamut.utils.hasLivePosition(mob)
            and bahamut.utils.horizontalDistance(mob.positionX, mob.positionZ, ally.positionX, ally.positionZ) <= allyStrikeRangeYalms then
            inRange = inRange + 1
        end
    end

    if inRange == 0 then
        return false
    end

    local nextStrike = state.allyStrikeAt[ally.actorId]
    if nextStrike ~= nil and elapsed < nextStrike then
        return false
    end

    state.allyStrikeAt[ally.actorId] = elapsed + allyStrikeIntervalSeconds

    local hp = ally:getHP()
    local damage = allyStrikeDamage * inRange
    if hp <= damage then
        ally:setHP(0)
        return true
    end

    ally:setHP(hp - damage)
    return false
end

-- Enmity does not decay, so Greinfarr is sent again only when idle.
local function sendGreinfarrToNearest(greinfarr, liveMobs)
    if greinfarr:isEngaged() or not bahamut.utils.hasLivePosition(greinfarr) then
        return
    end

    local nearest = nil
    local nearestDistance = greinfarrReachYalms
    for _, mob in pairs(liveMobs) do
        if bahamut.utils.hasLivePosition(mob) then
            local distance = bahamut.utils.horizontalDistance(
                mob.positionX, mob.positionZ, greinfarr.positionX, greinfarr.positionZ)
            if distance <= nearestDistance then
                nearest = mob
                nearestDistance = distance
            end
        end
    end

    if nearest ~= nil then
        bahamut.ally.engageTarget(greinfarr, nearest)
    end
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local owner = content:firstPlayer(area)
    local mobs = area:getMobs()
    local allies = area:getAllies()

    if not owner then return end

    local state = content:runOf(area)
    if not state then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    if state.done then
        if state.wonAt ~= nil then
            if elapsed - state.wonAt >= afterWinGraceSeconds then
                failDuty(state, area, starterPlayer)
            else
                content:raiseWithResend(state, 'wonAt', 'minemitesRouted', elapsed)
            end
        end

        return
    end

    if elapsed >= dutyLimitSeconds then
        failDuty(state, area, starterPlayer)
        return
    end

    content:sendReminders(state, area, elapsed)

    local niellefresne = nil
    local greinfarr = nil
    for i = 1, #allies do
        local ally = allies[i]
        if ally then
            if ally.actorId == state.niellefresneId then
                niellefresne = ally
            elseif ally.actorId == state.greinfarrId then
                greinfarr = ally
            end
        end
    end

    -- Retail sends the banner before combat, so the wave clock starts on that
    -- first sighting (ADOp43fayxY 00:02:23 to 00:02:33).
    if not state.bannerShown then
        if niellefresne == nil or greinfarr == nil then
            return
        end

        state.bannerShown = true
        state.bannerTick = state.tickCount
        state.nextSpawnSeconds = elapsed + firstWaveSeconds
        content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
        -- No game message carries the "'s group" form, so this objective is literal
        -- (jPj5vOPws7Q 00:07:19, TUqhCYBzF1I 00:02:03).
        starterPlayer:sendMessage(bahamut.messageType.SYSTEM, '',
            "Protect Niellefresne's group from harm.")
        content:sendLine(area, bahamut.gameMessage.TIME_REMAINING, dutyLimitMinutes)
        return
    end

    if niellefresne == nil or greinfarr == nil then
        content:sendLine(area, bahamut.gameMessage.M51_PARTY_DEFEATED_DUTY_WILL_NOW)
        failDuty(state, area, starterPlayer)
        return
    end

    local liveMobs = {}
    local liveCount = 0
    for i = 1, #mobs do
        local mob = mobs[i]
        if mob then
            liveMobs[mob.actorId % 256] = mob
            liveCount = liveCount + 1
        end
    end

    announceMinemiteKills(state, area, liveMobs)
    seedArrivedMinemites(state, area, owner, niellefresne, greinfarr, liveMobs, elapsed)
    resolveLureRequest(state, area, starterPlayer, owner, liveMobs, elapsed)
    holdLure(state, area, owner, niellefresne, greinfarr, liveMobs, elapsed)

    local pendingCount = 0
    for _ in pairs(state.pendingTargets) do
        pendingCount = pendingCount + 1
    end

    if state.spawnedCount < totalMinemites
        and (liveCount + pendingCount) < liveCap
        and state.nextSpawnSeconds ~= nil
        and elapsed >= state.nextSpawnSeconds then
        spawnNextMinemite(state, area, elapsed)
        -- Include the new slot in the win check before the roster sees it.
        pendingCount = pendingCount + 1
    end

    sendGreinfarrToNearest(greinfarr, liveMobs)

    if not state.greinfarrSpoke and (state.tickCount - state.bannerTick) * tickSeconds >= greinfarrBarkSeconds then
        state.greinfarrSpoke = true
        if not hasTalkedToGreinfarr(starterPlayer) then
            say(area, text.LURE_BLOODY_THINGS_ILL_SEE)
        end
    end

    if strikeAlly(state, niellefresne, liveMobs, elapsed)
        or strikeAlly(state, greinfarr, liveMobs, elapsed) then
        content:sendLine(area, bahamut.gameMessage.M51_PARTY_DEFEATED_DUTY_WILL_NOW)
        failDuty(state, area, starterPlayer)
        return
    end

    -- The last minemite ends the duty (text 38, jPj5vOPws7Q 00:11:41); never
    -- battleComplete, which the engine raises when the first wave clears.
    if state.spawnedCount >= totalMinemites and liveCount == 0 and pendingCount == 0 then
        say(area, text.SHE_MUST_TAKEN_PHRONTISTERY_QUICKLY)
        state.done = true
        content:raiseWithResend(state, 'wonAt', 'minemitesRouted', elapsed)
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and not state.done then
        failDuty(state, contentArea, player)
    end
end

return content
