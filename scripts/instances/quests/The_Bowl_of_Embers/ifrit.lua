-----------------------------------
-- Ifrit
-- The Bowl of Embers fight, shared by every version: Normal (It Kills with
-- Fire), Hard (Ifrit Bleeds, We Can Kill It) and Extreme. Each version is a
-- config below; its content script builds the fight with ifrit.newContent.
-- One move script serves every version; each version scales its moves.
-----------------------------------

bahamut = bahamut or {}
bahamut.ifrit = bahamut.ifrit or {}

local ifrit = bahamut.ifrit

-- A GM request for the next content tick of a running fight (!ifrit).
ifrit.requests = ifrit.requests or {}

function ifrit.request(request)
    ifrit.requests[#ifrit.requests + 1] = request
end

function ifrit.takeBenchRequests()
    local requests = ifrit.benchRequests
    ifrit.benchRequests = {}
    return requests
end

function ifrit.takeRequests()
    local requests = ifrit.requests
    ifrit.requests = {}
    return requests
end

-- !ifrit nails / nailsink: test-bench requests that run before the pull too.
ifrit.benchRequests = ifrit.benchRequests or {}

function ifrit.requestBench(request)
    ifrit.benchRequests[#ifrit.benchRequests + 1] = request
end

-- !ifrit pull: the caller Ifrit engages on the next tick of a fight not yet pulled.
function ifrit.requestPull(actorId)
    ifrit.pullTargetId = actorId
end

-- A move's magnitude is its catalog potency times the version's scale and
-- the move's own scale, when the version sets one. The scales come from the
-- config of the run that owns the caster, and only while it is tracked.
function ifrit.magnitude(caster, params, extra, move)
    local run = Content.actorRun(caster.actorId)
    local config = run and run.config
    local scale = config and config.damageScale or 1
    local moves = config and config.moveScale
    local moveScale = move ~= nil and moves ~= nil and moves[move] or 1
    return math.floor(params.basePotency * scale * moveScale * (extra or 1))
end

function ifrit.hellfireScale(caster)
    local run = Content.actorRun(caster.actorId)
    return run and run.hellfireScale or 1
end

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
-- The raid director starts a 30 minute clock (enter_ifrit.xiv: sum6a000 finish = start + 1800).
local dutyLimitSeconds = 30 * 60
-- The raid event shows a wipe or the time limit before it warps the party out;
-- if the owner's event never picks the signal up, the duty exits anyway.
local failFallbackSeconds = 20

-- Timings from the Hard capture.
-- A mark erupts 4 s after it goes up (23375 to 23374, 23404 to 23376).
local markToHit = 4
-- Nails come in reach this long after they spawn (property[0] 0 at t=394, 1 at t=400).
local nailSettleSeconds = 6
-- Nothing goes off this long after the Hellfire hit; retail's next move came 7 s later.
local hellfireRecoverSeconds = 8
-- Hellfire by nails still standing. Hard clear videos: about 2100 after Stoneskin
-- with three up, 9999 (a wipe) with all four; none up hits 1410-1994. One and
-- two up follow the three-nail rate [DESIGN].
local hellfireNailScale = { [0] = 1.0, 1.13, 1.26, 1.39, 10.0 }
local hellfireLethalScale = 10.0

-- Larger sets keep the four-nail shares [DESIGN]: three quarters standing hits
-- 1.39, rising evenly from none; more than three quarters is lethal.
local function hellfireScaleFor(left, total)
    if total <= #hellfireNailScale then
        return hellfireNailScale[math.min(left, #hellfireNailScale)]
    end

    local threeQuarters = math.floor(total * 3 / 4)
    if left > threeQuarters then
        return hellfireLethalScale
    end

    return 1.0 + (hellfireNailScale[3] - 1.0) * left / threeQuarters
end
local moveWindUp = 3
local nailFadeAnimation = bahamut.animation.IFRIT_NAIL_FADE
-- The fade comes 5 s after the KO like retail's shortest corpse [RCAP ifrit_fight
-- 8734, 8955], past the nail's 3.3 s dead timeline; the removal 3 s after it [DESIGN].
local nailFadeDelayMs = 5000
local nailRemoveGapMs = 3000
-- !ifrit nailtiming overrides both for later nails: { fadeMs, removeMs } from the death.
ifrit.nailTiming = ifrit.nailTiming or {}
-- The KO lost status a nail shows in retail (AbsorptionDamageStatus) [RCAP ifrit_fight 7754].
local nailDeathStatus = bahamut.statusEffect.STATUS_EFFECT_221023
-- No armour: retail nails took several times what Ifrit took from the same swings.
local nailDefense = 0

-- Arena centre and offsets from it (ifrit_fight.xiv, 0x00CE positions).
local centre = { x = 2526.600, y = 248.340, z = 2208.060 }
local cycloneCorner = 14.5
-- The triple Crimson Cyclone dashes from the edge the corners stand on.
local cycloneEdge = cycloneCorner * math.sqrt(2)

-- The arena circle the trusts stay inside: the far Plume points are 21 m out, the Cyclone
-- corners 20.5 m. The tanks hold Ifrit trustBossRing from the centre, facing out.
local trustArenaRadius = 22
local trustBossRing = 10
-- While Ifrit is gone for a Crimson Cyclone everyone backs off to this radius.
local trustRetreatRadius = 17
local trustRetreatSeconds = 10
-- The lane's half width, plus extra room because the model is wider than the hit.
local cycloneHalfWidth = 3.0
local trustLanePad = 2
-- Hazard radii are the catalog's area sizes. A hazard stays readable a short while past
-- its seconds, so trusts keep clear until the hit lands.
local eruptionRadius = 7.5
local plumeRadius = 7.5
-- Ifrit resists fire: trusts leave Fire, Fira, Firaga, Flare, Fists of Fire and Dragonfire Dive alone.
local trustAvoidedCommands = { 27310, 27311, 27312, 27318, 27104, 27268 }
-- Hellfire lands about 6 s after the stack call; the rest covers the hit.
local trustGatherSeconds = 10

-- { dx, dz, dy } from the centre: retail's four nails, then Extreme's outer ring
-- of eight at 17 m, between retail's axes [DESIGN]. The ring's dy is the
-- collision floor plus the 0.86 m retail's nails stand above it.
local nailOffsets =
{
    { 0.6,    -11.0,  1.00 },
    { 0.2,    11.1,   1.18 },
    { -11.5,  -2.0,   -0.39 },
    { 13.3,   -1.8,   0.88 },
    { 15.71,  6.51,   1.22 },
    { 6.51,   15.71,  1.73 },
    { -6.51,  15.71,  0.29 },
    { -15.71, 6.51,   -0.10 },
    { -15.71, -6.51,  -0.17 },
    { -6.51,  -15.71, 0.25 },
    { 6.51,   -15.71, 1.81 },
    { 15.71,  -6.51,  1.53 },
}

-- Radiant Plume: every point the three captured casts used, a 7 m lattice
-- around the centre. Each cast has the same make-up: both 21 m points, one 7 m
-- point and three 14 m points for 6 columns; both 7 m and five 14 m points for
-- 9. Which 7 m and 14 m points light up is random [DESIGN: the casts all differ].
local plumeFar = { { 0, 21 }, { 0, -21 } }
local plumeInner = { { 0, 7 }, { 0, -7 } }
local plumeMid = { { 14, 0 }, { -14, 0 }, { 14, 14 }, { 14, -14 }, { -14, 14 }, { -14, -14 } }

-- Extreme's two set patterns, which together cover the whole floor [DESIGN].
-- Outside: nine columns 16 m out, 40 degrees apart at a random turn, reach the
-- wall and leave a safe middle about 8.5-9.9 m across. Inside: four columns at
-- (+-5, +-5) cover the middle out to 10.6 m and leave the rest safe.
local plumeRingRadius = 16
local plumeRingCount = 9
local plumeBlock = { { 5, 5 }, { 5, -5 }, { -5, 5 }, { -5, -5 } }
-- Back to back, the second set marks this long after the first set's columns.
local plumeSecondGap = 1

local cmd =
{
    AUTO_FIRST = 23003,
    AUTO_SECOND = 23005,
    AUTO_HEAVY = 23360,
    SEAR = 23361,
    VULCAN_BURST = 23362,
    INCINERATE = 23363,
    ERUPTION_READY = 23364,
    CRIMSON_CYCLONE = 23365,
    CYCLONE_ECHO = 23366,
    PLUME_READY = 23367,
    RAGE = 23369,
    INVOKE = 23371,
    VANISH = 23372,
    APPEAR = 23373,
    ERUPTION = 23374,
    ERUPTION_MARK = 23375,
    PLUME = 23376,
    NAIL_APPEAR = 23377,
    HORNS_REGROW = 23378,
    PLUME_MARK = 23404,
    HELLFIRE = 23409,
    -- Extreme's second command set: Ifrit casts Sear himself.
    SEAR_BY_BOSS = 23577,
}

local anim =
{
    AUTO = bahamut.animation.BOSS_AUTO_ATTACK,
    AUTO_HEAVY = bahamut.animation.IFRIT_AUTO_HEAVY,
    ERUPTION_READY = bahamut.animation.IFRIT_ERUPTION_READY,
    ERUPTION_THROW = bahamut.animation.IFRIT_ERUPTION_THROW,
    PLUME_READY = bahamut.animation.IFRIT_PLUME_READY,
    PLUME_THROW = bahamut.animation.IFRIT_PLUME_THROW,
    MARK = bahamut.animation.IFRIT_MARK,
    RAGE = bahamut.animation.IFRIT_RAGE,
    INVOKE = bahamut.animation.IFRIT_INVOKE,
    VANISH = bahamut.animation.IFRIT_VANISH,
    APPEAR = bahamut.animation.IFRIT_APPEAR,
    HORNS_REGROW = bahamut.animation.IFRIT_HORNS_REGROW,
    CYCLONE_ECHO = bahamut.animation.IFRIT_CYCLONE_ECHO,
    NAIL_APPEAR = bahamut.animation.IFRIT_NAIL_APPEAR,
    -- A no-op result; it makes the client apply the actor's queued sub-stat.
    NONE = bahamut.animation.APPLY_QUEUED_SUB_STAT,
}

local text =
{
    READIES = 30127,
    RAGE = 34241,
    INVOKE = 34243,
    NAIL_APPEARS = 34244,
    NAIL_FADES = 34245,
    HORNS_REGROW = 34282,
    DRAWS_ENERGY = 34283,
}

-- SetActorSubStat bytes. Guard 0x40 is on every Ifrit actor from its spawn.
-- Mode bits play the model's timelines: on Ifrit 0x10 hides him and 0x40 is his
-- raging flames; on a marker 0x10 draws the Radiant Plume circle and 0x20 the
-- Eruption circle; on a nail 0x10 raises it. Ifrit readies under a chant.
local guardIfrit = 0x40
local modeHidden = 0x10
local modeFlames = 0x40
local modePlumeCircle = 0x10
local modeEruptionCircle = 0x20
local modeNailRisen = 0x10
local chantEruption = 0xD0
local chantPlume = 0xB0

local spawns = bahamut.battleNpcSpawn.THE_BOWL_OF_EMBERS

local function spawnList(prefix, count)
    local list = {}
    for i = 1, count do
        list[i] = spawns[prefix .. i]
    end

    return list
end

-- Hard is the retail fight (enter_ifrit.xiv, ifrit_fight.xiv). The other two
-- override what differs.
-- Phases follow Ifrit's HP per mille:
-- 1  pull to phase2Permille     auto-attacks only
-- 2  to phase3Permille          Crimson Cyclone, Eruption, Incinerate, Vulcan Burst
-- 3  to the next nail phase     raging flames, Sear, Radiant Plume
-- 4  nailPermilles[n]           infernal nails; Hellfire when they fall or at the cap
--    back to 3 while nail phases remain, else
-- 5  after the last Hellfire    he can fall
-- From lateAfterNails Hellfires on (default: all of them) Eruptions follow
-- players, Plume takes nine columns, Sear comes faster and the dash can triple.
local hard =
{
    damageScale = 1,
    -- Ifrit's swings in percent of a normal swing. The capture's 23360 hits
    -- about 125 % of the other two; 110 eases the tank for smaller healer groups.
    autoPotency = { first = 100, second = 100, heavy = 110 },
    -- Incinerate eased for the same reason.
    moveScale = { incinerate = 0.88 },
    phase2Permille = 725,
    phase3Permille = 548,
    nailPermilles = { 397 },
    nailsUsed = { 1, 2, 3, 4 },
    -- The first move is Crimson Cyclone, 4 s after the first 23360.
    firstMove = 'cyclone',
    moveGap = { 10, 14 },
    plume = true,
    plumeEvery = 40,
    cycloneMinGap = 25,
    cycloneChance = 0.35,
    cycloneMaxGap = nil,
    -- Three Ifrits dash once late: 'final', 'always' or 'never'.
    cycloneTriple = 'final',
    searGap = { 6, 9 },
    searGapAfterHellfire = { 4, 5 },
    searByBoss = false,
    eruptionWaves = { 1, 3 },
    eruptionFollowers = 3,
    eruptionFollowWaves = 3,
    -- Before the late phase each wave marks a random player, or follows this many.
    eruptionEarlyFollowers = nil,
    -- Followers come from everyone but Ifrit's target first.
    eruptionSparesTank = false,
    -- Plume: 'lattice' (retail's points) or Extreme's 'patterns'.
    plumeStyle = 'lattice',
    plumeBeforeRage = false,
    lateAfterNails = nil,
    hellfireCapSeconds = 90,
    hellfireDrawText = false,
    hornsRegrow = false,
    -- HP sits at the client's 32767 cap, so 13 % less damage taken stands in
    -- for 15 % more HP.
    damageTakenDown = 13,
}

-- No capture of Normal exists. Its level, HP, thresholds, counts, gaps and
-- damage scale are sized for four players at about level 25; Radiant Plume and
-- the triple Crimson Cyclone are left to the harder versions.
local normal =
{
    damageScale = 0.79,
    autoPotency = { first = 40, second = 40, heavy = 50 },
    moveScale = {},
    damageTakenDown = 0,
    phase2Permille = 850,
    phase3Permille = 550,
    nailPermilles = { 300 },
    -- The first two of retail's four, north and south of the centre.
    nailsUsed = { 1, 2 },
    moveGap = { 12, 16 },
    plume = false,
    cycloneMinGap = 45,
    cycloneChance = 0.3,
    cycloneTriple = 'never',
    searGap = { 8, 11 },
    searGapAfterHellfire = { 6, 8 },
    eruptionWaves = { 1, 1 },
    eruptionFollowers = 2,
    eruptionFollowWaves = 2,
    hellfireCapSeconds = 75,
}

-- No capture of Extreme exists. The record is retail clear videos and the client
-- data: three nail phases each followed by Hellfire, the horns regrowing with
-- each invoke (34282), the raging flames after the first Hellfire, every move
-- from the pull, and 34283 with the nails left. Ifrit casts Sear himself.
local extreme =
{
    damageScale = 1.15,
    autoPotency = { first = 95, second = 95, heavy = 105 },
    -- Sear always lands on the tank here: Ifrit casts it on his own spot.
    moveScale = { incinerate = 0.88, sear = 0.9 },
    phase2Permille = 1000,
    phase3Permille = false,
    -- Nail sets index nailOffsets: the middle four, the outer ring, then both.
    nailPermilles = { 800, 600, 300 },
    nailSets =
    {
        { 1, 2, 3, 4 },
        { 5, 6, 7, 8, 9, 10, 11, 12 },
        { 1, 2, 3, 4, 5, 6,  7,  8, 9, 10, 11, 12 },
    },
    lateAfterNails = 2,
    firstMove = false,
    cycloneMinGap = 150,
    cycloneMaxGap = 210,
    cycloneTriple = 'final',
    plumeStyle = 'patterns',
    plumeBeforeRage = true,
    -- Before the late phase one player is followed [DESIGN].
    eruptionEarlyFollowers = 1,
    eruptionSparesTank = true,
    searByBoss = true,
    hellfireCapSeconds = 80,
    hellfireDrawText = true,
    hornsRegrow = true,
    damageTakenDown = 39,
}

local function variant(overrides, spawnSet)
    local config = {}
    for key, value in pairs(hard) do config[key] = value end

    for key, value in pairs(overrides) do config[key] = value end

    config.spawns = spawnSet
    return config
end

ifrit.variants =
{
    normal = variant(normal,
        {
            boss = spawns.IFRIT_1,
            dummies = spawnList('IFRIT_DUMMY_', 9),
            nails = spawnList('INFERNAL_NAIL_', 2),
            images = spawnList('IFRIT_IMAGE_', 2),
            hotAir = spawns.IFRIT_HOT_AIR_1,
        }),
    hard = variant({},
        {
            boss = spawns.IFRIT_HARD_1,
            dummies = spawnList('IFRIT_HARD_DUMMY_', 9),
            nails = spawnList('IFRIT_HARD_NAIL_', 4),
            images = spawnList('IFRIT_HARD_IMAGE_', 3),
            hotAir = spawns.IFRIT_HARD_HOT_AIR_1,
        }),
    extreme = variant(extreme,
        {
            boss = spawns.IFRIT_EXTREME_1,
            dummies = spawnList('IFRIT_EXTREME_DUMMY_', 9),
            nails = spawnList('IFRIT_EXTREME_NAIL_', 12),
            images = spawnList('IFRIT_EXTREME_IMAGE_', 3),
        }),
}

local function after(state, seconds, fn, arg)
    state.timers[#state.timers + 1] = { at = state.tickCount + seconds, fn = fn, arg = arg }
end

local function setBusy(state, seconds)
    state.busyUntil = math.max(state.busyUntil, state.tickCount + seconds)
end

local function isBusy(state)
    return state.tickCount < state.busyUntil
end

local function randomRange(range)
    return math.random(range[1], range[2])
end

local function bossMode(state)
    local mode = 0
    if state.hidden then mode = mode + modeHidden end

    if state.raging then mode = mode + modeFlames end

    return mode
end

local function shuffled(list)
    local out = {}
    for i, value in ipairs(list) do out[i] = value end

    for i = #out, 2, -1 do
        local j = math.random(i)
        out[i], out[j] = out[j], out[i]
    end

    return out
end

local function nextDummyId(state)
    state.dummyTurn = state.dummyTurn % #state.dummyIds + 1
    return state.dummyIds[state.dummyTurn]
end

local function holdBoss(boss, held)
    local value = held and 1 or 0
    boss:setMobMod(bahamut.mobModifier.NO_MOVE, value)
    boss:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, value)
end

-- Vanished, Ifrit is out of play: nobody can select or hit him and anyone
-- swinging at him stops, but his enmity stays, so he comes back on the same
-- target.
local function vanishBoss(state, boss)
    state.hidden = true
    holdBoss(boss, true)
    boss:setAttackable(false, true)
    boss:setTargetable(false)
end

local function returnBoss(state, boss)
    state.hidden = false
    state.returnedAt = state.tickCount
    boss:setAttackable(true)
    boss:setTargetable(true)
end

local function setAutoAttacks(state, boss, phase)
    local potency = state.config.autoPotency
    boss:clearAutoAttacks()
    -- 23003 and 23005 alternate before the first phase change (40 of each);
    -- afterwards 23360 is most swings (13 of 16).
    boss:addAutoAttack(cmd.AUTO_FIRST, anim.AUTO, potency.first, 1)
    boss:addAutoAttack(cmd.AUTO_SECOND, anim.AUTO, potency.second, 1)
    if phase >= 2 then
        boss:addAutoAttack(cmd.AUTO_HEAVY, anim.AUTO_HEAVY, potency.heavy, 6)
    end
end

local function startRage(state, boss)
    state.raging = true
    boss:setSubStatMode(bossMode(state))
    boss:playAction(cmd.RAGE, anim.RAGE, text.RAGE, 1)
end

-- Builds a version's content object. outcome reports the end of the fight to
-- whatever entered it: bahamut.instanceRaid.outcome(key), or itKillsWithFire's.
function ifrit.newContent(variantName, outcome)
    local config = assert(ifrit.variants[variantName], 'ifrit.newContent: unknown version ' .. tostring(variantName))
    -- Every version shares one name: the owner's newest run counts across them,
    -- so a newer area of any version leaves their older one inert.
    local content = Raid:new({ name = 'ifrit' })

    local function spawnInto(state, area, director, spawnId)
        local mob = content:spawnGuarded(state, area, director, spawnId, guardIfrit, { bahamut.mobModifier.NO_EXP })
        if mob ~= nil then
            state.actorIds[#state.actorIds + 1] = mob.actorId
        end

        return mob
    end

    -- Helpers strike where the content aims them; nobody can select or hit them.
    local function spawnHelper(state, area, director, spawnId)
        local helper = spawnInto(state, area, director, spawnId)
        if helper ~= nil then
            content:makeHelper(helper)
        end

        return helper
    end

    -- The quest or raid owns the exit; a failure leaves a quest at the raid step.
    local function failDuty(state, area, reason, owner)
        for _, actorId in ipairs(state.actorIds) do
            content:forgetActor(state, actorId)
        end

        if content:raiseFailure(state, outcome, owner, reason, state.tickCount) then
            return
        end

        state.done = true
        outcome.exit(area, reason, owner)
    end

    function content.onCreate(starterPlayer, contentArea, director)
        local state =
        {
            config = config,
            ownerId = starterPlayer.actorId,
            hellfireScale = nil,
            done = false,
            tickCount = 0,
            actorIds = {},
            mobs = {},
            bossId = nil,
            dummyIds = {},
            hotAirId = nil,
            imageIds = {},
            nailIds = {},
            nailsSpawned = false,
            nailActive = {},
            nailSeen = {},
            nailPhases = 0,
            dummyTurn = 0,
            timers = {},
            pulledAt = nil,
            phase = 1,
            late = false,
            nailTotal = 0,
            raging = false,
            hidden = false,
            busyUntil = 0,
            nextMoveAt = 0,
            nextSearAt = nil,
            lastMove = nil,
            forceMove = nil,
            lastCycloneAt = -1000,
            lastPlumeAt = -1000,
            hellfireStarted = false,
            hellfireCapAt = nil,
            winSignalledAt = nil,
        }
        content:begin(contentArea, state)

        contentArea:setTrustArena(centre.x, centre.z, trustArenaRadius)
        contentArea:setTrustBossRing(trustBossRing)
        for _, commandId in ipairs(trustAvoidedCommands) do
            contentArea:avoidTrustCommand(commandId)
        end

        director:addMember(starterPlayer)
        director:addMember(director)

        local boss = spawnInto(state, contentArea, director, config.spawns.boss)
        if boss == nil then
            failDuty(state, contentArea, 'spawn', starterPlayer)
            return
        end

        if outcome.started ~= nil then
            outcome.started(starterPlayer)
        end

        state.bossId = boss.actorId
        boss:changeState(bahamut.actorState.ACTIVE)
        boss:setMobMod(bahamut.mobModifier.NO_LINK, 1)
        -- He cannot fall before his last Hellfire; its end lifts the lock.
        boss:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
        if config.damageTakenDown > 0 then
            boss:setMod(bahamut.modifier.DAMAGE_TAKEN_DOWN, config.damageTakenDown)
        end

        setAutoAttacks(state, boss, 1)

        -- The helpers stay passive until the pull: active from the spawn they broke
        -- the opening scene's skip, and passive they hide their effects.
        for i, spawnId in ipairs(config.spawns.dummies) do
            local dummy = spawnHelper(state, contentArea, director, spawnId)
            if dummy ~= nil then
                state.dummyIds[i] = dummy.actorId
            end
        end

        if config.spawns.hotAir ~= nil then
            local hotAir = spawnHelper(state, contentArea, director, config.spawns.hotAir)
            state.hotAirId = hotAir and hotAir.actorId or nil
        end

        -- The Crimson Cyclone images wait hidden until a dash.
        for i, spawnId in ipairs(config.spawns.images) do
            local image = spawnHelper(state, contentArea, director, spawnId)
            if image ~= nil then
                state.imageIds[i] = image.actorId
                image:setSubStatMode(modeHidden)
            end
        end

        director:startContentGroup()
    end

    local steps = {}

    -- The chant comes down directly before the throw, its own result (ifrit_fight.xiv).
    function steps.eruptionThrow(state, area, mobs)
        local boss = mobs[state.bossId]
        if boss == nil then return end

        boss:setChant(0)
        boss:playAction(cmd.ERUPTION_READY, anim.ERUPTION_THROW, 0, 0)
        holdBoss(boss, false)
    end

    local function markEruption(state, area, mobs, x, y, z)
        local dummyId = nextDummyId(state)
        local dummy = mobs[dummyId]
        if dummy == nil then return end

        dummy:warp(x, y, z, 0)
        -- The circle goes up before the mark's action, which carries it.
        dummy:setSubStatMode(modeEruptionCircle)
        dummy:playAction(cmd.ERUPTION_MARK, anim.MARK, 0, 1)
        area:addTrustHazard('erupt' .. dummyId, x, z, eruptionRadius, markToHit)
        after(state, markToHit, 'eruptionHit', { dummyId = dummyId, x = x, y = y, z = z })
    end

    -- Unfollowed, each wave marks a random player; followed, the marks re-mark
    -- each chosen player where they now stand.
    function steps.eruptionMark(state, area, mobs, followerIds)
        local players = content:livePlayers(area)
        if not followerIds then
            local player = players[math.random(math.max(#players, 1))]
            if player ~= nil then
                markEruption(state, area, mobs, player.positionX, player.positionY, player.positionZ)
            end

            return
        end

        for _, player in ipairs(players) do
            if followerIds[player.actorId] then
                markEruption(state, area, mobs, player.positionX, player.positionY, player.positionZ)
            end
        end
    end

    function steps.eruptionHit(state, area, mobs, mark)
        local dummy = mobs[mark.dummyId]
        if dummy == nil then return end

        dummy:setSubStatMode(0)
        dummy:useSkillAt(cmd.ERUPTION, mark.x, mark.y, mark.z, 0)
    end

    function steps.plumeThrow(state, area, mobs)
        local boss = mobs[state.bossId]
        if boss == nil then return end

        boss:setChant(0)
        boss:playAction(cmd.PLUME_READY, anim.PLUME_THROW, 0, 0)
        holdBoss(boss, false)
    end

    function steps.plumeHit(state, area, mobs, marks)
        for _, mark in ipairs(marks) do
            local dummy = mobs[mark.dummyId]
            if dummy ~= nil then
                dummy:setSubStatMode(0)
                dummy:useSkillAt(cmd.PLUME, mark.x, centre.y, mark.z, 0)
            end
        end
    end

    -- Crimson Cyclone (ifrit_fight.xiv, t0 = the vanish): +1 Ifrit to the centre,
    -- +2 image A to one diagonal corner, +3 A appears, +4 image B waits on the
    -- opposite corner, +6 A dashes through the centre, +7 B answers, +8 B vanishes
    -- and A goes to the centre, +10 Ifrit returns where he left. Retail used both
    -- diagonals and either end.
    local function showImage(image, shown, flames)
        local mode = shown and 0 or modeHidden
        if flames then mode = mode + modeFlames end

        image:setSubStatMode(mode)
    end

    function steps.cycloneCentre(state, area, mobs)
        local boss = mobs[state.bossId]
        if boss ~= nil then
            boss:warp(centre.x, centre.y, centre.z, boss.rotation or 0)
        end
    end

    -- Under the vanish bit the flames light before the appear, so the image arrives
    -- burning; lit with the appear they visibly build up after it. The no-op result
    -- makes the client apply the queued sub-stat.
    local function igniteImage(state, image)
        if not state.raging then return end

        image:setSubStatMode(modeHidden + modeFlames)
        image:playAction(0, anim.NONE, 0, 1)
    end

    function steps.cycloneImageA(state, area, mobs, lane)
        local image = mobs[state.imageIds[1]]
        if image == nil then return end

        image:warp(lane.ax, centre.y, lane.az, lane.facing)
        igniteImage(state, image)
    end

    function steps.cycloneAppearA(state, area, mobs, lane)
        local image = mobs[state.imageIds[1]]
        if image == nil then return end

        showImage(image, true, state.raging)
        image:playAction(cmd.APPEAR, anim.APPEAR, 0, 1)
        -- The lane is readable from here (the image stands on its corner) until the dash 3 s later.
        area:addTrustHazardLine('cyclone', lane.ax, lane.az, lane.bx, lane.bz, cycloneHalfWidth + trustLanePad, 3)
    end

    -- B waits hidden on the far corner facing along the dash.
    function steps.cycloneImageB(state, area, mobs, lane)
        local image = mobs[state.imageIds[2]]
        if image == nil then return end

        image:warp(lane.bx, centre.y, lane.bz, lane.facing)
        igniteImage(state, image)
    end

    -- A hides as the dash starts, or it snaps back to its corner when the motion ends.
    function steps.cycloneDash(state, area, mobs, lane)
        local image = mobs[state.imageIds[1]]
        if image == nil then return end

        showImage(image, false, false)
        image:useSkillAt(cmd.CRIMSON_CYCLONE, lane.ax, centre.y, lane.az, 0, lane.facing)
    end

    function steps.cycloneEcho(state, area, mobs, lane)
        local image = mobs[state.imageIds[2]]
        if image == nil then return end

        showImage(image, true, state.raging)
        image:playAction(cmd.CYCLONE_ECHO, anim.CYCLONE_ECHO, 0, 1)
    end

    function steps.cycloneVanishB(state, area, mobs, lane)
        local image = mobs[state.imageIds[2]]
        if image ~= nil then
            showImage(image, false, false)
            image:playAction(cmd.VANISH, anim.VANISH, 0, 1)
        end

        local imageA = mobs[state.imageIds[1]]
        if imageA ~= nil then
            imageA:warp(centre.x, centre.y, centre.z, lane.facing)
        end
    end

    -- The triple dash [DESIGN, from retail screenshots and videos of three
    -- Ifrits dashing one after another; the Hard capture wipes before one]:
    -- three of four neighbouring points on the edge each send an image through
    -- the centre, 1 s apart, each on the single dash's timing.
    function steps.tripleImage(state, area, mobs, lane)
        local image = mobs[state.imageIds[lane.image]]
        if image == nil then return end

        image:warp(lane.ax, centre.y, lane.az, lane.facing)
        igniteImage(state, image)
    end

    function steps.tripleAppear(state, area, mobs, lane)
        local image = mobs[state.imageIds[lane.image]]
        if image == nil then return end

        showImage(image, true, state.raging)
        image:playAction(cmd.APPEAR, anim.APPEAR, 0, 1)
        area:addTrustHazardLine('cyclone' .. lane.image, lane.ax, lane.az, 2 * centre.x - lane.ax, 2 * centre.z - lane.az,
            cycloneHalfWidth + trustLanePad, 3)
    end

    function steps.tripleDash(state, area, mobs, lane)
        local image = mobs[state.imageIds[lane.image]]
        if image == nil then return end

        showImage(image, false, false)
        image:useSkillAt(cmd.CRIMSON_CYCLONE, lane.ax, centre.y, lane.az, 0, lane.facing)
    end

    function steps.tripleGone(state, area, mobs, lane)
        local image = mobs[state.imageIds[lane.image]]
        if image ~= nil then
            image:warp(centre.x, centre.y, centre.z, lane.facing)
        end
    end

    -- Retail order: the no-op result, the reposition, the sub-stat, then the appear.
    function steps.cycloneReturn(state, area, mobs, lane)
        local boss = mobs[state.bossId]
        if boss == nil then return end

        boss:playAction(0, anim.NONE, 0, 1)
        boss:warp(lane.returnX, lane.returnY, lane.returnZ, lane.returnRot)
        area:clearTrustRetreat()
        returnBoss(state, boss)
        boss:setSubStatMode(bossMode(state))
        boss:playAction(cmd.APPEAR, anim.APPEAR, 0, 1)
        -- Held through the appear: a swing that reaches the client before the appear
        -- lands cuts his fade-in. Retail's first swing came 2 s after it.
        after(state, 2, 'bossRelease', false)
    end

    function steps.bossRelease(state, area, mobs)
        local boss = mobs[state.bossId]
        if boss ~= nil then
            holdBoss(boss, false)
        end
    end

    -- Extreme: the horns grow back with each invoke.
    function steps.hornsRegrow(state, area, mobs)
        local boss = mobs[state.bossId]
        if boss ~= nil then
            boss:playAction(cmd.HORNS_REGROW, anim.HORNS_REGROW, text.HORNS_REGROW, 1)
        end
    end

    -- The set of the nail phase under way, or the first before any.
    local function nailSet(state)
        if config.nailSets ~= nil then
            return config.nailSets[math.max(state.nailPhases, 1)]
        end

        return config.nailsUsed
    end

    function steps.spawnNails(state, area, mobs)
        local director = area:getContentDirector()
        -- A spawn always gets the same actor id. A corpse from an earlier wave
        -- still on its removal timer would come back as the new, already dead nail.
        for nailId in pairs(state.nailCorpses or {}) do
            getWorldManager():despawnActor(nailId)
        end

        state.nailCorpses = {}
        state.nailIds = {}
        state.nailActive = {}
        state.nailSeen = {}
        local set = nailSet(state)
        state.nailTotal = #set
        for _, slot in ipairs(set) do
            local nail = spawnInto(state, area, director, config.spawns.nails[slot])
            if nail ~= nil then
                state.nailIds[#state.nailIds + 1] = nail.actorId
                state.nailCorpses[nail.actorId] = true
                nail:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, 1)
                nail:setMobMod(bahamut.mobModifier.NO_MOVE, 1)
                -- Retail's KO and corpse removal packet for packet; only the delays are ours [DESIGN].
                nail:setMobMod(bahamut.mobModifier.RETAIL_KO, 1)
                nail:setMobMod(bahamut.mobModifier.DEATH_STATUS_LOSS, nailDeathStatus)
                nail:setMobMod(bahamut.mobModifier.DEATH_TEXT, text.NAIL_FADES)
                nail:setMobMod(bahamut.mobModifier.DEATH_FADE, nailFadeAnimation)
                nail:setMobMod(bahamut.mobModifier.DEATH_FADE_DELAY, ifrit.nailTiming.fadeMs or nailFadeDelayMs)
                nail:setMobMod(bahamut.mobModifier.CORPSE_MS, ifrit.nailTiming.removeMs or (nailFadeDelayMs + nailRemoveGapMs))
                -- Retail's nails die with main state 3, which holds the sunk pose;
                -- the normal 1 lets the nail stand again [RCAP ifrit_fight 7755].
                nail:setMobMod(bahamut.mobModifier.DEATH_STATE, 3)
                nail:setMod(bahamut.modifier.DEFENSE, nailDefense)
                nail:setAttackable(false)
                nail:setTargetable(false)
                local offset = nailOffsets[slot]
                local nx, nz = centre.x + offset[1], centre.z + offset[2]
                nail:warp(nx, centre.y + offset[3], nz, bahamut.utils.faceRotation(nx, nz, centre.x, centre.z))
            end
        end

        state.nailsSpawned = true
        -- The rise follows the spawn: sent with it, the client drops it and the nails stay sunk.
        after(state, 2, 'nailsAppear', false)
        after(state, 5, 'nailsAnnounce', false)
        after(state, nailSettleSeconds, 'nailsSettle', false)
    end

    -- Test bench: the sunk pose (main state 3, applied by a no-op result), then
    -- the real death after the given delay.
    -- A sunk nail is dead to the mob list, so the kill goes through the owner's
    -- 2-argument setHP, which reaches any actor in the area.
    function steps.benchNailKill(state, area, mobs, nailIds)
        if state.starter == nil then return end

        for _, nailId in ipairs(nailIds) do
            state.starter:setHP(nailId, 0)
        end
    end

    -- reverse sends the no-op result first and the state after it.
    local function benchNailSink(state, mobs, delay, reverse)
        local nailIds = {}
        for _, nailId in ipairs(state.nailIds) do
            local nail = mobs[nailId]
            if nail ~= nil then
                if reverse then
                    nail:playAction(0, anim.NONE, 0, 1)
                    nail:changeState(bahamut.actorState.DEAD2)
                else
                    nail:changeState(bahamut.actorState.DEAD2)
                    nail:playAction(0, anim.NONE, 0, 1)
                end

                nailIds[#nailIds + 1] = nailId
            end
        end

        if delay then
            after(state, delay, 'benchNailKill', nailIds)
        end
    end

    -- Test bench: nails back to the risen, living pose. A sunk nail is dead to
    -- the mob list, so its state goes through the owner's handle.
    local function benchNailReset(state, mobs)
        for _, nailId in ipairs(state.nailIds) do
            if state.starter ~= nil then
                state.starter:changeState(nailId, bahamut.actorState.PASSIVE)
            end

            local nail = mobs[nailId]
            if nail ~= nil then
                nail:setSubStatMode(modeNailRisen)
                nail:playAction(cmd.NAIL_APPEAR, anim.NAIL_APPEAR, 0, 1)
            end
        end
    end

    function steps.nailsAppear(state, area, mobs)
        for _, nailId in ipairs(state.nailIds) do
            local nail = mobs[nailId]
            if nail ~= nil then
                nail:setSubStatMode(modeNailRisen)
                nail:playAction(cmd.NAIL_APPEAR, anim.NAIL_APPEAR, 0, 1)
            end
        end
    end

    function steps.nailsAnnounce(state, area, mobs)
        for _, nailId in ipairs(state.nailIds) do
            if mobs[nailId] ~= nil then
                content:sendLine(area, text.NAIL_APPEARS)
            end
        end
    end

    -- A nail in reach stays passive; it goes active only when first hit.
    function steps.nailsSettle(state, area, mobs)
        for _, nailId in ipairs(state.nailIds) do
            local nail = mobs[nailId]
            if nail ~= nil then
                nail:setAttackable(true)
                nail:setTargetable(true)
                area:setTrustPriorityTarget(nail, true)
            end
        end
    end

    -- Hellfire (ifrit_fight.xiv): the last nail falls, Ifrit vanishes, appears at the
    -- centre 2 s later, readies Hellfire 2 s after that and burns the arena 2 s on.
    function steps.hellfireAppear(state, area, mobs)
        local boss = mobs[state.bossId]
        if boss == nil then return end

        boss:warp(centre.x, centre.y, centre.z, boss.rotation or 0)
        returnBoss(state, boss)
        boss:setSubStatMode(bossMode(state))
        boss:playAction(cmd.APPEAR, anim.APPEAR, 0, 1)
    end

    -- The readies (chant 0xA0, motion 0x6F000010, text 30127) come from the move's catalog cast.
    function steps.hellfireCast(state, area, mobs)
        local boss = mobs[state.bossId]
        if boss == nil then return end

        boss:useSkillAt(cmd.HELLFIRE, centre.x, centre.y, centre.z, 2000)
        after(state, 3, 'hellfireDone', false)
    end

    -- More nail phases to come: back to the raging rotation. After the last one
    -- he can fall, and phase 5 begins.
    function steps.hellfireDone(state, area, mobs)
        local boss = mobs[state.bossId]
        local final = state.nailPhases >= #config.nailPermilles
        state.phase = final and 5 or 3
        if state.nailPhases >= (config.lateAfterNails or #config.nailPermilles) then
            state.late = true
        end

        state.hellfireStarted = false
        state.hellfireScale = nil
        if boss ~= nil then
            boss:setMod(bahamut.modifier.MINIMUM_HP_LOCK, final and 0 or 1)
            holdBoss(boss, false)
            -- Without a rage threshold the flames come with the first Hellfire.
            if not state.raging then
                startRage(state, boss)
            end
        end

        -- Trusts stay stacked through the recovery so the healers' area heals reach everyone.
        area:setTrustRecover(hellfireRecoverSeconds)
        setBusy(state, hellfireRecoverSeconds)
        state.nextMoveAt = state.tickCount + hellfireRecoverSeconds
        state.nextSearAt = state.tickCount + hellfireRecoverSeconds
        -- Retail plumed 7 s after the Hellfire hit.
        if config.plume then
            state.forceMove = 'plume'
        end
    end

    local function runTimers(state, area, mobs, owner)
        for _, timer in ipairs(content:takeDueTimers(state, state.tickCount)) do
            local arg = timer.arg
            if arg == nil then arg = owner end

            steps[timer.fn](state, area, mobs, arg)
        end
    end

    -- Vulcan Burst and Incinerate: Ifrit's own moves; the catalog cast gives the
    -- 2 s readies and its chant (0xF0, 0xE0).
    local function useBossSkill(state, boss, command)
        if not boss:isEngaged() then
            return false
        end

        boss:useSkillAt(command, boss.positionX, boss.positionY, boss.positionZ, 2000)
        setBusy(state, 4)
        return true
    end

    -- Sear: IfritHotAir jumps onto Ifrit and burns everyone within 8 of him. In
    -- Extreme Ifrit casts it himself.
    local function sear(state, mobs, boss)
        if config.searByBoss then
            boss:useSkillAt(cmd.SEAR_BY_BOSS, boss.positionX, boss.positionY, boss.positionZ, 0)
            return
        end

        local hotAir = mobs[state.hotAirId]
        if hotAir == nil then return end

        hotAir:warp(boss.positionX, boss.positionY, boss.positionZ, boss.rotation or 0)
        hotAir:useSkillAt(cmd.SEAR, boss.positionX, boss.positionY, boss.positionZ, 0)
    end

    -- Shuffled, with Ifrit's target last when the version spares the tank.
    local function eruptionCandidates(area, boss)
        local players = shuffled(content:livePlayers(area))
        if not config.eruptionSparesTank then
            return players, #players
        end

        local others, tank = {}, nil
        for _, player in ipairs(players) do
            if player.actorId == boss.target then
                tank = player
            else
                others[#others + 1] = player
            end
        end

        local count = #others
        if tank ~= nil then others[#others + 1] = tank end

        return others, count
    end

    -- Eruption: Ifrit readies for 3 s; a marker jumps onto a player 1 s in, marks
    -- and erupts 4 s later. Waves come 2 s apart. Late, marks follow
    -- eruptionFollowers players; after a tank-sparing version's last Hellfire,
    -- everyone but the tank (solo, the tank, so the move shows [DESIGN]).
    local function eruption(state, area, boss)
        local followerIds = false
        local waves = randomRange(config.eruptionWaves)
        local followers = config.eruptionEarlyFollowers
        if state.late then
            followers = config.eruptionFollowers
        end

        if followers ~= nil then
            local players, others = eruptionCandidates(area, boss)
            if state.phase >= 5 and config.eruptionSparesTank then
                followers = math.max(others, 1)
            end

            followerIds = {}
            for i = 1, math.min(followers, #players) do
                followerIds[players[i].actorId] = true
            end

            waves = config.eruptionFollowWaves
        end

        boss:setChant(chantEruption)
        boss:playAction(cmd.ERUPTION_READY, anim.ERUPTION_READY, text.READIES, 1)
        holdBoss(boss, true)
        after(state, 3, 'eruptionThrow', false)
        for wave = 1, waves do
            after(state, 1 + (wave - 1) * 2, 'eruptionMark', followerIds)
        end

        setBusy(state, 1 + (waves - 1) * 2 + markToHit + 1)
        return true
    end

    -- Retail's lattice: six points, nine late.
    local function plumePoints(count)
        local points = {}
        for _, point in ipairs(plumeFar) do points[#points + 1] = point end

        local innerCount, midCount = 1, 3
        if count >= 9 then innerCount, midCount = 2, 5 end

        local inner, mid = shuffled(plumeInner), shuffled(plumeMid)
        for i = 1, innerCount do points[#points + 1] = inner[i] end

        for i = 1, midCount do points[#points + 1] = mid[i] end

        return shuffled(points)
    end

    local function plumeRing()
        local points = {}
        local turn = math.random() * 2 * math.pi / plumeRingCount
        for k = 0, plumeRingCount - 1 do
            local angle = turn + k * 2 * math.pi / plumeRingCount
            points[#points + 1] = { math.cos(angle) * plumeRingRadius, math.sin(angle) * plumeRingRadius }
        end

        return points
    end

    -- Extreme picks outside 40 %, inside 30 %, scattered 30 % [DESIGN]; late,
    -- both sets back to back in a random order.
    local function plumeSets(state)
        if config.plumeStyle ~= 'patterns' then
            return { plumePoints(state.late and 9 or 6) }
        end

        if state.late then
            if math.random() < 0.5 then
                return { plumeRing(), plumeBlock }
            end

            return { plumeBlock, plumeRing() }
        end

        local roll = math.random(100)
        if roll <= 40 then return { plumeRing() } end

        if roll <= 70 then return { plumeBlock } end

        return { plumePoints(6) }
    end

    local function markPlumes(state, area, points)
        local marks = {}
        for i, point in ipairs(points) do
            local dummyId = state.dummyIds[i]
            if dummyId ~= nil then
                marks[#marks + 1] = { dummyId = dummyId, x = centre.x + point[1], z = centre.z + point[2] }
            end
        end

        for _, mark in ipairs(marks) do
            local dummy = state.mobs[mark.dummyId]
            if dummy ~= nil then
                dummy:warp(mark.x, centre.y, mark.z, 0)
                dummy:setSubStatMode(modePlumeCircle)
                dummy:playAction(cmd.PLUME_MARK, anim.MARK, 0, 1)
                area:addTrustHazard('plume' .. mark.dummyId, mark.x, mark.z, plumeRadius, markToHit)
            end
        end

        state.dummyTurn = #marks % #state.dummyIds
        after(state, markToHit, 'plumeHit', marks)
    end

    function steps.plumeSecond(state, area, mobs, points)
        markPlumes(state, area, points)
    end

    -- Radiant Plume: Ifrit readies 23367 for 3 s as the markers take their points
    -- and mark them; the columns go up 4 s after the marks. A second set marks
    -- plumeSecondGap after the first set's columns.
    local function radiantPlume(state, area, boss)
        local sets = plumeSets(state)
        boss:setChant(chantPlume)
        boss:playAction(cmd.PLUME_READY, anim.PLUME_READY, text.READIES, 1)
        holdBoss(boss, true)
        markPlumes(state, area, sets[1])
        after(state, 3, 'plumeThrow', false)
        local busy = markToHit + 2
        if sets[2] ~= nil then
            after(state, markToHit + plumeSecondGap, 'plumeSecond', sets[2])
            busy = busy + plumeSecondGap + markToHit
        end

        state.lastPlumeAt = state.tickCount
        setBusy(state, busy)
        return true
    end

    local function vanishForCyclone(state, boss)
        vanishBoss(state, boss)
        -- The vanish bit goes before the vanish motion (ifrit_fight.xiv order).
        boss:setSubStatMode(bossMode(state))
        boss:playAction(cmd.VANISH, anim.VANISH, 0, 1)
    end

    local function returnLane(boss)
        return
        {
            returnX = boss.positionX,
            returnY = boss.positionY,
            returnZ = boss.positionZ,
            returnRot = boss.rotation or 0,
        }
    end

    local function tripleCyclone(state, area, boss)
        local first = math.random(0, 7)
        local skip = math.random(0, 3)
        local lanes = {}
        for j = 0, 3 do
            if j ~= skip then
                local angle = (first + j) * math.pi / 4
                local ox, oz = math.cos(angle) * cycloneEdge, math.sin(angle) * cycloneEdge
                lanes[#lanes + 1] =
                {
                    image = #lanes + 1,
                    ax = centre.x + ox,
                    az = centre.z + oz,
                    facing = bahamut.utils.faceRotation(centre.x + ox, centre.z + oz, centre.x - ox, centre.z - oz),
                }
            end
        end

        area:setTrustRetreat(trustRetreatRadius, trustRetreatSeconds)
        for i, lane in ipairs(lanes) do
            area:addTrustHazardLine('cyclone' .. i, lane.ax, lane.az, 2 * centre.x - lane.ax, 2 * centre.z - lane.az,
                cycloneHalfWidth + trustLanePad, 6)
        end

        vanishForCyclone(state, boss)
        after(state, 1, 'cycloneCentre', false)
        for i, lane in ipairs(lanes) do
            local offset = i - 1
            after(state, 2 + offset, 'tripleImage', lane)
            after(state, 3 + offset, 'tripleAppear', lane)
            after(state, 6 + offset, 'tripleDash', lane)
            after(state, 8 + offset, 'tripleGone', lane)
        end

        local last = #lanes - 1
        after(state, 10 + last, 'cycloneReturn', returnLane(boss))
        state.lastCycloneAt = state.tickCount
        setBusy(state, 12 + last)
        return true
    end

    local function crimsonCyclone(state, area, mobs, boss)
        local triple = config.cycloneTriple == 'always' or (config.cycloneTriple == 'final' and state.late)
        if triple and #state.imageIds >= 3 then
            return tripleCyclone(state, area, boss)
        end

        local sx = math.random() < 0.5 and 1 or -1
        local sz = math.random() < 0.5 and 1 or -1
        local lane = returnLane(boss)
        lane.ax = centre.x + sx * cycloneCorner
        lane.az = centre.z + sz * cycloneCorner
        lane.bx = centre.x - sx * cycloneCorner
        lane.bz = centre.z - sz * cycloneCorner
        lane.facing = bahamut.utils.faceRotation(lane.ax, lane.az, lane.bx, lane.bz)

        -- Trusts back off to the edge as he jumps and keep out of the lane until the dash (+6).
        area:setTrustRetreat(trustRetreatRadius, trustRetreatSeconds)
        area:addTrustHazardLine('cyclone', lane.ax, lane.az, lane.bx, lane.bz, cycloneHalfWidth + trustLanePad, 6)

        vanishForCyclone(state, boss)
        -- With the vanish three markers take the centre and both ends of the lane.
        for i, point in ipairs({ { centre.x, centre.z }, { lane.ax, lane.az }, { lane.bx, lane.bz } }) do
            local dummy = mobs[state.dummyIds[i]]
            if dummy ~= nil then
                dummy:warp(point[1], centre.y, point[2], lane.facing)
            end
        end

        after(state, 1, 'cycloneCentre', lane)
        after(state, 2, 'cycloneImageA', lane)
        after(state, 3, 'cycloneAppearA', lane)
        after(state, 4, 'cycloneImageB', lane)
        after(state, 6, 'cycloneDash', lane)
        after(state, 7, 'cycloneEcho', lane)
        after(state, 8, 'cycloneVanishB', lane)
        after(state, 10, 'cycloneReturn', lane)
        state.lastCycloneAt = state.tickCount
        setBusy(state, 12)
        return true
    end

    -- Radiant Plume every plumeEvery seconds once raging; Crimson Cyclone at its
    -- chance once its gap has passed (always after its longest gap); otherwise one
    -- of the other three, never the same twice running.
    local function nextMove(state, area, mobs, boss)
        local move = state.forceMove
        if move == nil then
            local sinceCyclone = state.tickCount - state.lastCycloneAt
            if config.plume and (state.raging or config.plumeBeforeRage) and
                state.tickCount - state.lastPlumeAt >= config.plumeEvery then
                move = 'plume'
            elseif (config.cycloneMaxGap ~= nil and sinceCyclone >= config.cycloneMaxGap) or
                (sinceCyclone >= config.cycloneMinGap and math.random() < config.cycloneChance) then
                move = 'cyclone'
            else
                local pool = {}
                for _, candidate in ipairs({ 'eruption', 'incinerate', 'vulcan' }) do
                    if candidate ~= state.lastMove then pool[#pool + 1] = candidate end
                end

                move = pool[math.random(#pool)]
            end
        end

        local started = false
        if move == 'plume' then
            started = radiantPlume(state, area, boss)
        elseif move == 'cyclone' then
            started = crimsonCyclone(state, area, mobs, boss)
        elseif move == 'eruption' then
            started = eruption(state, area, boss)
        elseif move == 'incinerate' then
            started = useBossSkill(state, boss, cmd.INCINERATE)
        elseif move == 'vulcan' then
            started = useBossSkill(state, boss, cmd.VULCAN_BURST)
            -- A Sear flinch as Vulcan Burst lands makes the client drop its knockback motion.
            if started and state.nextSearAt ~= nil then
                state.nextSearAt = math.max(state.nextSearAt, state.tickCount + 4)
            end
        end

        if not started then
            holdBoss(boss, false)
            return
        end

        state.forceMove = nil
        state.lastMove = move
        state.nextMoveAt = math.max(state.tickCount + randomRange(config.moveGap), state.busyUntil + 1)
        if move == 'incinerate' or move == 'vulcan' then
            holdBoss(boss, false)
        end
    end

    -- A swing still playing on the client swallows the next move's motion, so
    -- Ifrit stops swinging first. Retail never started a move within 3 s of a swing.
    local function windUp(state, area, mobs, boss)
        if state.windUpUntil == nil then
            holdBoss(boss, true)
            state.windUpUntil = state.tickCount + moveWindUp
        end

        if state.tickCount < state.windUpUntil then return end

        state.windUpUntil = nil
        nextMove(state, area, mobs, boss)
    end

    local function enterPhase2(state, boss)
        state.phase = 2
        setAutoAttacks(state, boss, 2)
        if config.firstMove then
            state.forceMove = config.firstMove
            state.nextMoveAt = state.tickCount + 4
        else
            -- The gaps to the first Crimson Cyclone and Plume count from here.
            state.nextMoveAt = state.tickCount + randomRange(config.moveGap)
            state.lastCycloneAt = state.tickCount
            state.lastPlumeAt = state.tickCount
        end
    end

    -- 23369 "Ifrit is engulfed in raging flames." with the flames on; Sear follows
    -- 6 s later and Radiant Plume 8 s later.
    local function enterPhase3(state, boss)
        state.phase = 3
        startRage(state, boss)
        setBusy(state, 2)
        state.nextSearAt = state.tickCount + 6
        state.lastPlumeAt = state.tickCount + 8 - config.plumeEvery
        state.nextMoveAt = math.max(state.nextMoveAt, state.tickCount + 8)
    end

    -- 23371 "Ifrit invokes an infernal nail."; the nails come up 1 s later.
    local function enterPhase4(state, boss)
        state.phase = 4
        state.nailPhases = state.nailPhases + 1
        state.nailsSpawned = false
        state.hellfireStarted = false
        boss:playAction(cmd.INVOKE, anim.INVOKE, text.INVOKE, 0)
        setBusy(state, 3)
        state.hellfireCapAt = state.tickCount + config.hellfireCapSeconds
        after(state, 1, 'spawnNails', false)
        if config.hornsRegrow then
            setBusy(state, 4)
            after(state, 2, 'hornsRegrow', false)
        end
    end

    -- With nails still up when the cap runs out they fade, and Hellfire hits harder
    -- for each one. Ifrit takes no damage from the vanish to the hit.
    local function startHellfire(state, area, mobs, boss)
        state.hellfireStarted = true
        -- Nothing else goes off until the Hellfire hit.
        state.nextSearAt = nil
        local left = 0
        for _, nailId in ipairs(state.nailIds) do
            if mobs[nailId] ~= nil then
                left = left + 1
            end
        end

        if left > 0 and config.hellfireDrawText then
            content:sendLine(area, text.DRAWS_ENERGY, boss, left)
        end

        for _, nailId in ipairs(state.nailIds) do
            if mobs[nailId] ~= nil then
                getWorldManager():despawnActor(nailId)
                content:sendLine(area, text.NAIL_FADES)
            end
        end

        state.nailIds = {}
        state.hellfireScale = hellfireScaleFor(left, math.max(state.nailTotal, left))
        -- Trusts stack on their healer, who shields the stack first; retail parties stacked under
        -- Stoneskin for every Hellfire.
        area:setTrustGather(trustGatherSeconds)

        vanishBoss(state, boss)
        boss:setMod(bahamut.modifier.MINIMUM_HP_LOCK, boss:getHP())
        boss:setSubStatMode(bossMode(state))
        boss:playAction(cmd.VANISH, anim.VANISH, 0, 1)
        after(state, 2, 'hellfireAppear', false)
        after(state, 4, 'hellfireCast', false)
        setBusy(state, 9)
    end

    -- A fallen nail drops out of the area's live mobs; a hit one goes active. A
    -- spawn reaches the live mobs a tick late, so a nail counts as fallen only
    -- once it has been seen standing. The KO itself sends "fades away" (DEATH_TEXT).
    local function runNails(state, area, mobs)
        local standing = {}
        for _, nailId in ipairs(state.nailIds) do
            local nail = mobs[nailId]
            if nail == nil and not state.nailSeen[nailId] then
                standing[#standing + 1] = nailId
            elseif nail ~= nil then
                state.nailSeen[nailId] = true
                standing[#standing + 1] = nailId
                if not state.nailActive[nailId] and nail.getHP ~= nil and nail:getHP() < nail:getMaxHP() then
                    state.nailActive[nailId] = true
                    nail:changeState(bahamut.actorState.ACTIVE)
                end
            end
        end

        state.nailIds = standing
    end

    local function runPull(state, mobs, boss)
        if not boss:isEngaged() then
            return false
        end

        state.pulledAt = state.tickCount
        for _, helperId in ipairs(state.dummyIds) do
            local helper = mobs[helperId]
            if helper ~= nil then helper:changeState(bahamut.actorState.ACTIVE) end
        end

        local hotAir = mobs[state.hotAirId]
        if hotAir ~= nil then hotAir:changeState(bahamut.actorState.ACTIVE) end

        for _, imageId in ipairs(state.imageIds) do
            local image = mobs[imageId]
            if image ~= nil then image:changeState(bahamut.actorState.ACTIVE) end
        end

        return true
    end

    local function runFight(state, area, mobs, boss)
        local permille = math.floor(boss:getHP() * 1000 / math.max(boss:getMaxHP(), 1))

        -- One phase change per tick, only between moves.
        if not isBusy(state) then
            local nailAt = config.nailPermilles[state.nailPhases + 1]
            if state.phase == 1 and permille <= config.phase2Permille then
                enterPhase2(state, boss)
                return
            elseif state.phase == 2 and config.phase3Permille and permille <= config.phase3Permille then
                enterPhase3(state, boss)
                return
            elseif (state.phase == 3 or (state.phase == 2 and not config.phase3Permille)) and
                nailAt ~= nil and permille <= nailAt then
                enterPhase4(state, boss)
                return
            end
        end

        if state.phase == 4 and state.nailsSpawned then
            runNails(state, area, mobs)
            if not state.hellfireStarted and not isBusy(state) and
                (#state.nailIds == 0 or state.tickCount >= state.hellfireCapAt) then
                startHellfire(state, area, mobs, boss)
                return
            end
        end

        if state.raging and not state.hidden and state.nextSearAt ~= nil and state.tickCount >= state.nextSearAt and
            state.tickCount >= (state.returnedAt or 0) + 2 then
            sear(state, mobs, boss)
            state.nextSearAt = state.tickCount +
                randomRange(state.late and config.searGapAfterHellfire or config.searGap)
        end

        if (state.phase >= 2 and not state.hellfireStarted) or state.forceMove ~= nil then
            if not isBusy(state) and state.tickCount >= state.nextMoveAt then
                windUp(state, area, mobs, boss)
            end
        end
    end

    -- !ifrit: HP per mille, or a move on the next tick whatever the phase.
    local function runRequests(state, area, mobs, boss)
        for _, request in ipairs(ifrit.takeRequests()) do
            if request.damageTakenUp ~= nil then
                boss:setMod(bahamut.modifier.DAMAGE_TAKEN_UP, request.damageTakenUp)
            elseif request.hp ~= nil then
                boss:setHP(math.max(1, math.floor(boss:getMaxHP() * request.hp / 1000)))
            elseif request.move == 'sear' then
                sear(state, mobs, boss)
            elseif request.move == 'hellfire' then
                state.phase = 4
                state.nailPhases = math.max(state.nailPhases, 1)
                state.nailsSpawned = true
                state.hellfireStarted = false
                state.busyUntil = 0
                startHellfire(state, area, mobs, boss)
            elseif request.move ~= nil then
                state.forceMove = request.move
                state.busyUntil = 0
                state.nextMoveAt = 0
                windUp(state, area, mobs, boss)
            end
        end
    end

    local function runWin(state, area, owner)
        local elapsed = state.tickCount * tickSeconds
        local signal = outcome.winSignal(owner)
        if state.winSignalledAt == nil then
            for _, actorId in ipairs(state.actorIds) do
                content:forgetActor(state, actorId)
                if actorId ~= state.bossId then
                    getWorldManager():despawnActor(actorId)
                end
            end

            if outcome.won ~= nil then
                outcome.won(owner)
            end
        end

        content:raiseWithResend(state, 'winSignalledAt', signal, elapsed)
    end

    function content.onUpdate(starterPlayer, area)
        if not area then return end

        local state = content:runOf(area)
        if not state or state.done then return end

        state.tickCount = state.tickCount + 1
        state.starter = starterPlayer
        if state.failAt ~= nil then
            -- The raid event clears the pending entry when it takes the failure.
            if outcome.pendingFailure(starterPlayer) == nil then
                state.done = true
            elseif (state.tickCount - state.failAt) * tickSeconds >= failFallbackSeconds then
                state.done = true
                outcome.clearFailure(starterPlayer)
                outcome.exit(area, state.failReason, starterPlayer)
            end

            return
        end

        if state.winSignalledAt ~= nil then
            runWin(state, area, starterPlayer)
            return
        end

        if state.tickCount * tickSeconds >= dutyLimitSeconds then
            failDuty(state, area, 'time', starterPlayer)
            return
        end

        local mobs = {}
        for _, mob in ipairs(content:listOf(area:getMobs())) do
            if mob then mobs[mob.actorId] = mob end
        end

        state.mobs = mobs

        local boss = mobs[state.bossId]
        if boss == nil or not bahamut.utils.hasLivePosition(boss) then
            -- Before the pull a missing Ifrit is a spawn still reaching the session;
            -- after his last Hellfire it is his death.
            if state.pulledAt ~= nil and state.phase >= 5 then
                runWin(state, area, starterPlayer)
            end

            return
        end

        if state.pulledAt == nil and ifrit.pullTargetId ~= nil then
            boss:engage(ifrit.pullTargetId)
            ifrit.pullTargetId = nil
        end

        for _, request in ipairs(ifrit.takeBenchRequests()) do
            if request.nails then
                -- A second raise replaces the first set rather than stacking on it.
                for _, nailId in ipairs(state.nailIds or {}) do
                    getWorldManager():despawnActor(nailId)
                end

                state.nailIds = {}
                steps.spawnNails(state, area, mobs)
            elseif request.nailReset then
                benchNailReset(state, mobs)
            elseif request.nailMode ~= nil then
                -- The no-op result makes the client apply the queued sub-stat.
                for _, nailId in ipairs(state.nailIds or {}) do
                    local nail = mobs[nailId]
                    if nail ~= nil then
                        nail:setSubStatMode(request.nailMode)
                        if not request.quiet then nail:playAction(0, anim.NONE, 0, 1) end
                    end
                end
            elseif request.nailSink ~= nil then
                benchNailSink(state, mobs, request.nailSink, request.reverse)
            end
        end

        if state.pulledAt == nil then
            runTimers(state, area, mobs, starterPlayer)
            if not runPull(state, mobs, boss) then
                return
            end
        end

        -- area:getPlayers() skips a knocked-out player, so an empty roster is a wipe.
        if #content:livePlayers(area) == 0 then
            failDuty(state, area, 'ko', starterPlayer)
            return
        end

        runTimers(state, area, mobs, starterPlayer)
        runRequests(state, area, mobs, boss)
        runFight(state, area, mobs, boss)
    end

    function content.onAbort(player, contentArea, director)
        local state = content:runOf(contentArea)
        if state and not state.done then
            failDuty(state, contentArea, 'abort', player)
        end
    end

    return content
end

return ifrit
