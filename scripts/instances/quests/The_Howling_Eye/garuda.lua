-----------------------------------
-- Garuda
-- The Howling Eye: Garuda's mechanics, shared by every version of the fight.
-- A version is a config in garuda.variants (normal: In for Garuda Wakening,
-- hard: Taming the Tempest); newContent builds its content object. The move
-- scripts under actions/mobskills read the running version through this table.
-----------------------------------

-- No packet capture of the Howling Eye exists. Sources:
-- [CL]     1.23b client data: the command sheet (23536-23573), actor classes
--          2209501-2209519, worldMaster text 34281, the arena ring collider
--          sgrp_r0f0_grd_ring_h (radius 21) and the monolith colliders.
-- [video]  "FFXIV 1.0 Garuda Hard" (YouTube goKSqF9fldE, 1.23b, 8x Lv50),
--          cited as m:ss: Hard's timings, damage and phase order.
-- [web]    2012 forum guides (1.22): SE forum threads 43880, 44302, 44328,
--          44438 and 51171. Where they disagree with the video, the video wins.
-- [DESIGN] everything else.
--
-- Hard:
--   phase 1  pull to 60 %: a basic every 6-20 s, mostly Wicked Wheel [video].
--            Every 54 s Mistral Song from an arena edge; a standing monolith
--            shelters whoever is behind it and loses a tier. Six Razor Plumes
--            18 s after each Song; a plume that bursts by a monolith breaks a tier.
--   phase 2  60 %: no more Songs; the next Plumage is two waves; 5 s after the
--            last plume Aerial Blast hits everyone, harder for every tier lost
--            [video 3:49-4:41.5]. Every monolith collapses. Forced at 20 % [web].
--   phase 3  40 % or more after Aerial Blast: a Mistral jump each minute
--            (Shriek from an edge first), mobile plumes between [web].
--   phase 4  under 40 %: a final pattern every 80 s (warped air and the
--            mirages first, then west wind, south wind or warped air at random)
--            [video 4:55-6:14].
-- Normal keeps a cycle of five moves every 8 s, holds HP at 50 % for Aerial
-- Blast and raises the west wind after it; it has no final patterns.

bahamut = bahamut or {}
bahamut.garuda = bahamut.garuda or {}

local garuda = bahamut.garuda

-- GM requests for the next content tick of a running fight (!garuda).
garuda.requests = garuda.requests or {}

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60
-- The raid event shows a wipe or the time limit before it warps the party out;
-- if the owner's event never takes the signal, the duty exits anyway.
local failFallbackSeconds = 20

local cmd =
{
    AUTO = 23536,
    DOWNBURST = 23537,
    WHEEL = 23538,
    SLIPSTREAM = 23539,
    SONG = 23540,
    SHRIEK = 23541,
    -- 23542 and 23543 are unnamed GarudaOthers rows; they carry the rise and the landing [DESIGN].
    TAKEOFF = 23542,
    LAND = 23543,
    PLUMAGE = 23544,
    AERIAL = 23546,
    LANCE = 23550,
    TUMULT = 23552,
    WHIRLWIND = 23556,
    EYE = 23559,
}

-- Readies to hit in seconds, the sheet's cast times [CL]; a version's cast table overrides by name.
local castSeconds =
{
    wheel = 1,
    downburst = 1,
    slipstream = 3,
    aerial = 3,
    song = 1,
    shriek = 2,
}

local moveName =
{
    [cmd.WHEEL] = 'wheel',
    [cmd.DOWNBURST] = 'downburst',
    [cmd.SLIPSTREAM] = 'slipstream',
}

local basicCommand =
{
    wheel = cmd.WHEEL,
    slipstream = cmd.SLIPSTREAM,
    downburst = cmd.DOWNBURST,
}

local basics = { cmd.WHEEL, cmd.SLIPSTREAM, cmd.DOWNBURST }

local anim =
{
    AUTO = bahamut.animation.BOSS_AUTO_ATTACK,
    -- Cast type 11 readies (cast_mon_11), as the native readies of a type 11 move.
    READY = bahamut.animation.GARUDA_READY,
    -- m851 slots 12, 13 and 9: rise, landing and feather release [DESIGN].
    TAKEOFF = bahamut.animation.GARUDA_TAKEOFF,
    LAND = bahamut.animation.GARUDA_LAND,
    PLUMAGE = bahamut.animation.GARUDA_PLUMAGE,
    -- A no-op result; it makes the client apply the actor's queued sub-stat.
    COMMIT = bahamut.animation.APPLY_QUEUED_SUB_STAT,
    -- m526 slot 5 plays only the shake motion cbbm_sp_01: no effect and no queued mode applied [CL].
    ROCK_SHAKE = bahamut.animation.GARUDA_ROCK_SHAKE,
    ROCK_COLLAPSE = bahamut.animation.GARUDA_ROCK_COLLAPSE,
}

local text =
{
    READIES = 30127,
    -- "The air around you begins to warp and bend..." [CL]
    WARPED_AIR = 34281,
}

-- Monolith (m526): three tiers. SetActorSubStat mode bits clear them (top
-- 0x10, middle 0x20, base 0x40), kept cumulative so a client that loads the
-- rock late rebuilds it; 0x80 clears them all. Slots 1-4 break the top, middle,
-- base and all [CL slot names; DESIGN tier order].
local rockMode = { [3] = 0, [2] = 0x10, [1] = 0x30, [0] = 0x70 }
local rockBreak =
{
    [3] = bahamut.animation.GARUDA_ROCK_BREAK_TOP,
    [2] = bahamut.animation.GARUDA_ROCK_BREAK_MIDDLE,
    [1] = bahamut.animation.GARUDA_ROCK_BREAK_BASE,
}
local rockCollapseMode = 0x80
-- Wind column modes: 0x10 the whirlwind loop, 0x20 the typhoon loop [DESIGN].
local windTornado = 0x10
local windTyphoon = 0x20
-- Guard 0x40 is on every Garuda actor, as on Ifrit's: without it invisible helpers take the target.
local guard = 0x40

-- Arena centre: the centre of the ring collider sgrp_r0f0_grd_ring_h [CL].
-- Every other point is an offset from it.
local centre = { x = 1504.0, y = 302.0, z = -256.0 }
local edgeRadius = 19
local plumeRing = 17
local southRadius = 14
local side = 14
-- Monoliths stand on the zone's colliders sgrp_grd_obj1/obj2/obj3/obj3 [CL].
local rockOffsets = { { 6.4, -5.8 }, { -4.9, 4.9 }, { -6.4, -6.5 }, { 7.9, 6.6 } }
local edges = { { 0, -edgeRadius }, { edgeRadius, 0 }, { 0, edgeRadius }, { -edgeRadius, 0 } }
-- A monolith shelters a player when it stands this close to the line from Garuda.
local rockCover = 4.5
local rockJumpGap = 3
local satinSpawn = { 0, 17 }

-- Area sizes (the sheet's range read as the area's size, as for Ifrit) live in
-- the catalog; these are the ones the content checks itself.
local coneRadius = 10
local songRadius = 30
local shriekRadius = 22
local lanceRadius = 8
local tumultRadius = 5
local whirlwindRadius = 7
local eyeOuter = 44
local coneDegrees = 90
-- Wicked Wheel chips a monolith only when the spin reaches its body.
local wheelRockRadius = 6
local wheelReach = 8
local mirageDiagonal = 8.5
-- Seconds before its burst a plume readies; before that a monolith plume heads for its pillar.
local plumeWarn = 3
local plumeGoto = 6
local plumeAtRock = 3
-- A wind column that just came on waits this long before it first hits.
local windArm = 2.5

-- Hard [DESIGN unless marked]. Level and HP of every actor are in the zone's
-- spawn rows (data/zones/the_howling_eye/mobs.yaml).
local hard =
{
    -- Percent off all damage Garuda takes: the video's party took her to 60 % in about 3:00.
    damageTakenDown = 45,
    -- Scales every move script; keeps each hit's share of HP as in the video.
    damageScale = 0.65,
    moveScale = {},
    -- Swings in percent of a normal swing: about 22 % of the tank's HP [video].
    autoPotency = 90,
    cloneAutoPotency = 80,
    -- Percent off the kind of damage each mirage resists.
    cloneResist = 90,
    -- HP per mille.
    aerialAt = 600,
    aerialHold = false,
    aerialForceAt = 200,
    finalAt = 400,
    finalHold = false,
    -- random: basics on their own timer; cycle: five moves in turn every moveGap s.
    rotation = 'random',
    moveGap = 8,
    -- Min, mode and max s between basics: median about 12 [video].
    basicGap = { 6, 10, 20 },
    -- Seen 8 / 2 / 1 before Aerial Blast, 3 / 3 after it [video].
    basicWeights =
    {
        before = { wheel = 8, downburst = 2, slipstream = 1 },
        after = { downburst = 1, slipstream = 1 },
    },
    -- Readies to hit [video 0:54, 2:51].
    cast = { wheel = 2.5, downburst = 2 },
    -- Tiers each basic takes from the monoliths it reaches: Wicked Wheel only shakes them.
    basicsBreakRocks = { wheel = 0 },
    edgeMistral = 'song',
    songSpot = 'edge',
    edgeRandom = true,
    songFirst = 40,
    -- Takeoffs 54 s apart [video 1:04, 1:58.5, 2:52].
    songEvery = 54,
    -- A cone of 100-120 degrees [web].
    songDegrees = 110,
    -- A plume wave after each Song takeoff [video 1:22.5, 2:15.5, 3:11].
    plumesAfterSong = 18,
    -- By landing spot: takeoff to landing, landing to readies, readies to hit.
    -- Takeoff to hit 5.5-8.5 s [video]; Shriek's long wind-up can be outrun and
    -- Song at the tank fires almost at once [web].
    jumpTiming =
    {
        rock = { 2, 1.5, 3 },
        edge = { 2, 1, 3 },
        target = { 2, 0.5, 1 },
    },
    jumpFirst = 20,
    -- About once a minute [web].
    jumpEvery = 60,
    plumesAfterJump = 30,
    shriekAfter = true,
    plumeWave = 6,
    -- A plume bursts 10-15 s after it appears [web].
    plumeLife = 15,
    mobilePlumeLife = 20,
    -- The video's 16 plumes [3:49] wiped a test party.
    aerialPlumes = { 5, 5 },
    -- The big wave comes this long after the last Plumage [video 3:11 to 3:49]
    -- and at least bigWaveMin s after HP passes aerialAt.
    bigWaveAfter = 38,
    bigWaveMin = 5,
    -- Last plume to Aerial Blast [video 4:30 to 4:35].
    aerialLead = 5,
    -- Aerial Blast scale by monolith tiers left (12 = all standing), interpolated:
    -- ~2000 with most up, ~3500 when plumes leaked, 9999 with none [video 4:41.5; web].
    aerialCurve = { { 12, 1.0 }, { 9, 1.0 }, { 7, 1.75 }, { 3, 4.25 }, { 0, 4.95 } },
    windAfterAerial = false,
    windTick = 2,
    -- The west wind's safe disc, about 0.68 of the arena radius [web].
    eyeInner = 14,
    eyeInnerFinal = 14,
    eyeFinalScale = 1.5,
    southPeriod = 40,
    pulseOn = 4,
    pulsePeriod = 8,
    -- A new final pattern this long after one starts [video 4:55 to 6:14]; warped air first.
    patternSpan = 80,
    finalFirst = 3,
    -- Aerial Blast to the first pattern under finalAt [video 4:41.5 to 4:55].
    finalDelay = 13,
    -- Warped-air text to the mirages [video 4:55 to 4:58].
    mirageDelay = 3,
    patternWarp = false,
    southSpan = 62,
    cloneGap = { 40, 45 },
    -- No triple Shriek: the video's mirages lived 124 s. A number is s to it (1.22 guides: 60).
    cloneConverge = false,
    -- Each mirage's next move, Downburst only [video].
    cloneAct = { 10, 15 },
    cloneMove = 'downburst',
    cloneRunMax = 2,
    satinArm = 3,
    satinLife = 30,
    satinPlumeLife = 30,
    spawns =
    {
        boss = 'GARUDA_HARD_1',
        rocks = { 'GARUDA_HARD_MONOLITH_1', 'GARUDA_HARD_MONOLITH_2', 'GARUDA_HARD_MONOLITH_3', 'GARUDA_HARD_MONOLITH_4' },
        plumes =
        {
            'GARUDA_HARD_PLUME_1',
            'GARUDA_HARD_PLUME_2',
            'GARUDA_HARD_PLUME_3',
            'GARUDA_HARD_PLUME_4',
            'GARUDA_HARD_PLUME_5',
            'GARUDA_HARD_PLUME_6',
            'GARUDA_HARD_PLUME_7',
            'GARUDA_HARD_PLUME_8',
            'GARUDA_HARD_PLUME_9',
            'GARUDA_HARD_PLUME_10',
        },
        winds = { 'GARUDA_HARD_TYPHOON_1', 'GARUDA_HARD_TYPHOON_2', 'GARUDA_HARD_TYPHOON_3', 'GARUDA_HARD_TYPHOON_4' },
        satin = 'SATIN_PLUME_1',
        suparna = 'SUPARNA_1',
        chirada = 'CHIRADA_1',
    },
}

-- Normal: Lv44, 15,000 HP, plumes Lv42 with 600 HP, between the journal's
-- Lv40 and the quest's Lv45 as Lesser Ifrit sits between his [DESIGN].
local normalOverrides =
{
    damageTakenDown = 0,
    damageScale = 0.85,
    -- Normal's hits keep their own scale, apart from the fit to Hard's video.
    moveScale = { wheel = 0.694, downburst = 0.634, slipstream = 1.076, song = 0.5375, featherlance = 0.805, eye = 0.395 },
    autoPotency = 100,
    aerialAt = 500,
    aerialHold = true,
    aerialPlumes = { 12 },
    finalAt = false,
    shriekAfter = false,
    rotation = 'cycle',
    windAfterAerial = true,
    cast = {},
    basicsBreakRocks = true,
    edgeRandom = false,
    songDegrees = 90,
    jumpTiming = false,
    plumeLife = 25,
    mobilePlumeLife = 15,
    aerialCurve = { { 12, 0.504 }, { 0, 1.513 } },
    spawns =
    {
        boss = 'GARUDA_1',
        rocks = { 'MONOLITH_1', 'MONOLITH_2', 'MONOLITH_3', 'MONOLITH_4' },
        plumes =
        {
            'RAZOR_PLUME_1',
            'RAZOR_PLUME_2',
            'RAZOR_PLUME_3',
            'RAZOR_PLUME_4',
            'RAZOR_PLUME_5',
            'RAZOR_PLUME_6',
            'RAZOR_PLUME_7',
            'RAZOR_PLUME_8',
            'RAZOR_PLUME_9',
            'RAZOR_PLUME_10',
            'RAZOR_PLUME_11',
            'RAZOR_PLUME_12',
        },
        winds = { 'GARUDA_TYPHOON_1' },
    },
}

local function variant(name, overrides)
    local config = {}
    for key, value in pairs(hard) do config[key] = value end

    for key, value in pairs(overrides or {}) do config[key] = value end

    config.name = name
    return config
end

garuda.variants =
{
    hard = variant('hard'),
    normal = variant('normal', normalOverrides),
}

local steps = {}

local function after(run, seconds, fn, arg)
    run.timers[#run.timers + 1] = { at = run.t + seconds, fn = fn, arg = arg }
end

local function cancel(run, fn)
    local kept = {}
    for _, timer in ipairs(run.timers) do
        if timer.fn ~= fn then kept[#kept + 1] = timer end
    end

    run.timers = kept
end

local function setBusy(run, seconds)
    run.busyUntil = math.max(run.busyUntil, run.t + seconds)
end

local function isBusy(run)
    return run.t < run.busyUntil
end

local function randRange(range)
    if type(range) == 'table' then return math.random(range[1], range[2]) end

    return range
end

local function randTri(range)
    local low, mode, high = range[1], range[2], range[3]
    local u = math.random()
    if u < (mode - low) / (high - low) then
        return low + math.sqrt(u * (high - low) * (mode - low))
    end

    return high - math.sqrt((1 - u) * (high - low) * (high - mode))
end

local function dist(x1, z1, x2, z2)
    local dx, dz = x1 - x2, z1 - z2
    return math.sqrt(dx * dx + dz * dz)
end

local function inCone(x, z, fx, fz, px, pz, radius, degrees)
    local d = dist(px, pz, x, z)
    if d > radius then return false end

    if d < 0.01 then return true end

    local off = math.atan2(pz - z, px - x) - math.atan2(fz - z, fx - x)
    off = math.atan2(math.sin(off), math.cos(off))
    return math.abs(off) <= degrees * math.pi / 360
end

local function clampArena(x, z, radius)
    local d = dist(x, z, centre.x, centre.z)
    if d <= radius then return x, z end

    return centre.x + (x - centre.x) * radius / d, centre.z + (z - centre.z) * radius / d
end

local function randomPlayer(run)
    local players = run.content:livePlayers(run.area)
    return players[math.random(math.max(#players, 1))]
end

local function farthestFromCentre(run)
    local best, bestDistance = nil, -1
    for _, player in ipairs(run.content:livePlayers(run.area)) do
        local d = dist(player.positionX, player.positionZ, centre.x, centre.z)
        if d > bestDistance then best, bestDistance = player, d end
    end

    return best
end

local function partyCentroid(run)
    local sx, sz, n = 0, 0, 0
    for _, player in ipairs(run.content:livePlayers(run.area)) do
        sx, sz, n = sx + player.positionX, sz + player.positionZ, n + 1
    end

    if n == 0 then return nil end

    return sx / n, sz / n
end

local function countWithin(run, x, z, inner, outer)
    local n = 0
    for _, player in ipairs(run.content:livePlayers(run.area)) do
        local d = dist(player.positionX, player.positionZ, x, z)
        if d >= inner and d <= outer then n = n + 1 end
    end

    return n
end

local function mob(run, actorId)
    if actorId == nil then return nil end

    local found = run.mobs[actorId]
    if found ~= nil and bahamut.utils.hasLivePosition(found) then return found end

    return nil
end

local function actorOf(run, who)
    if who == 'boss' then return mob(run, run.bossId) end

    local clone = run.clones[who]
    return clone and mob(run, clone.id) or nil
end

local function targetOf(run, actor)
    local targetId = actor.target
    if targetId ~= nil then
        for _, player in ipairs(run.content:livePlayers(run.area)) do
            if player.actorId == targetId then return player end
        end
    end

    return randomPlayer(run)
end

local function spawnId(name)
    return bahamut.battleNpcSpawn.THE_HOWLING_EYE[name]
end

local function spawnInto(run, name)
    local id = name and spawnId(name)
    if id == nil then return nil end

    return run.content:spawnGuarded(run, run.area, run.area:getContentDirector(), id, guard,
        { bahamut.mobModifier.NO_EXP, bahamut.mobModifier.NO_LINK })
end

-- Scenery and emitters: nobody can select or hit them.
local function spawnHelper(run, name)
    local helper = spawnInto(run, name)
    if helper ~= nil then
        run.content:makeHelper(helper)
    end

    return helper
end

local function despawn(run, actorId)
    if actorId == nil then return end

    getWorldManager():despawnActor(actorId)
    run.content:forgetActor(run, actorId)
end

local function hold(actor, held)
    local value = held and 1 or 0
    actor:setMobMod(bahamut.mobModifier.NO_MOVE, value)
    actor:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, value)
end

local function holdStill(actor)
    actor:setMobMod(bahamut.mobModifier.NO_MOVE, 1)
end

local function castOf(run, command)
    local name = moveName[command]
    if name and run.cfg.cast[name] then return run.cfg.cast[name] end

    return castSeconds[name] or 2
end

-- Fires a move now, at a ground point. exclude lists the players the move
-- passes over; the move scripts read it through garuda.spares.
local function fire(run, actor, command, x, z, facing, exclude)
    run.exclude[actor.actorId] = exclude
    actor:useSkillAt(command, x, centre.y, z, 0, facing)
end

local function hpLock(run, boss, permille)
    if boss == nil then return end

    if not permille or permille <= 0 then
        boss:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 0)
    else
        boss:setMod(bahamut.modifier.MINIMUM_HP_LOCK, math.max(1, math.floor(boss:getMaxHP() * permille / 1000)))
    end
end

local function rockStanding(rock)
    return rock.tiers - rock.hits > 0
end

local function rockX(i) return centre.x + rockOffsets[i][1] end

local function rockZ(i) return centre.z + rockOffsets[i][2] end

-- The standing monolith nearest (x, z): its index and world x, z.
local function nearestRock(run, x, z)
    local best, bestDistance = nil, 1e9
    for i, rock in ipairs(run.rocks) do
        if rockStanding(rock) then
            local d = dist(rockX(i), rockZ(i), x, z)
            if d < bestDistance then best, bestDistance = i, d end
        end
    end

    if best == nil then return nil end

    return best, rockX(best), rockZ(best)
end

local function tiersLeft(run)
    local n = 0
    for _, rock in ipairs(run.rocks) do n = n + math.max(0, rock.tiers - rock.hits) end

    return n
end

local function sheltered(run, bx, bz, player)
    local lx, lz = player.positionX - bx, player.positionZ - bz
    local length2 = lx * lx + lz * lz
    if length2 <= 0.01 then return false end

    for i, rock in ipairs(run.rocks) do
        if rock.tiers > 0 then
            local rx, rz = rockX(i), rockZ(i)
            local t = ((rx - bx) * lx + (rz - bz) * lz) / length2
            if t > 0.10 and t < 0.95 and dist(bx + lx * t, bz + lz * t, rx, rz) <= rockCover then
                return true
            end
        end
    end

    return false
end

-- Amount in tiers (default 1); fractions add up until a whole tier breaks. A
-- hit that completes no tier shakes the rock; one that does plays that tier's
-- break on the next rock tick. One tier a second at most, so every break plays.
local function damageRock(run, i, amount)
    local rock = run.rocks[i]
    if rock == nil or not rockStanding(rock) then return end

    local chip = rock.chip + (amount or 1)
    local whole = math.floor(chip + 1e-6)
    rock.chip = chip - whole
    if whole > 0 then
        rock.hits = rock.hits + whole
        return
    end

    local actor = mob(run, rock.id)
    if actor ~= nil then actor:playAction(0, anim.ROCK_SHAKE, 0, 1) end
end

local function rocksHitBy(run, command, x, z, fx, fz, amount)
    if run.phase >= 3 then return end

    for i = 1, #run.rocks do
        local rx, rz = rockX(i), rockZ(i)
        local hit = false
        if command == cmd.WHEEL then
            hit = dist(x, z, rx, rz) <= wheelRockRadius
        elseif command == cmd.SHRIEK then
            hit = dist(x, z, rx, rz) <= shriekRadius
        elseif command == cmd.SONG then
            hit = inCone(x, z, fx, fz, rx, rz, songRadius, run.cfg.songDegrees)
        elseif command == cmd.SLIPSTREAM or command == cmd.DOWNBURST then
            hit = inCone(x, z, fx, fz, rx, rz, coneRadius, coneDegrees)
        end

        if hit then damageRock(run, i, amount) end
    end
end

-- The sub-stat goes before the break motion, which applies it.
local function rocksTick(run)
    for i, rock in ipairs(run.rocks) do
        if rock.hits > 0 and rock.tiers > 0 then
            local tiers = rock.tiers
            rock.hits = rock.hits - 1
            rock.tiers = tiers - 1
            local actor = mob(run, rock.id)
            if actor ~= nil then
                actor:setSubStatMode(rockMode[tiers - 1])
                actor:playAction(0, rockBreak[tiers], 0, 1)
                if tiers - 1 == 0 then after(run, 1, 'rockGone', i) end
            end
        end
    end
end

function steps.rockGone(run, i)
    local rock = run.rocks[i]
    if rock == nil or rock.gone then return end

    rock.gone = true
    despawn(run, rock.id)
end

local function collapseRocks(run)
    for i, rock in ipairs(run.rocks) do
        rock.tiers, rock.hits, rock.chip = 0, 0, 0
        local actor = mob(run, rock.id)
        if actor ~= nil then
            actor:setSubStatMode(rockCollapseMode)
            actor:playAction(0, anim.ROCK_COLLAPSE, 0, 1)
            after(run, 1, 'rockGone', i)
        end
    end
end

-- By caster ('boss', 'suparna', 'chirada'); forced is the command, else the
-- three in turn. The cone points where the target stood at the readies.
local function basicSpecial(run, who, forced)
    local actor = actorOf(run, who)
    if actor == nil or run.casting[who] ~= nil then return false end

    local target = targetOf(run, actor)
    if target == nil then return false end

    local command = forced
    if command == nil then
        local n = run.basicTurn[who] or 0
        command = basics[n % #basics + 1]
        run.basicTurn[who] = n + 1
    end

    -- Wicked Wheel is a melee spin: not out of reach of her target [video 4:26].
    if command == cmd.WHEEL and dist(actor.positionX, actor.positionZ, target.positionX, target.positionZ) > wheelReach then
        return false
    end

    local cast = castOf(run, command)
    run.casting[who] = { command = command, fx = target.positionX, fz = target.positionZ }
    hold(actor, true)
    actor:playAction(command, anim.READY, text.READIES, 1)
    after(run, cast, 'basicHit', who)
    if who == 'boss' then setBusy(run, cast + 1) end

    return true
end

function steps.basicHit(run, who)
    local casting = run.casting[who]
    run.casting[who] = nil
    local actor = actorOf(run, who)
    if actor == nil or casting == nil then return end

    local x, z = actor.positionX, actor.positionZ
    fire(run, actor, casting.command, x, z, bahamut.utils.faceRotation(x, z, casting.fx, casting.fz))
    local breaks = run.cfg.basicsBreakRocks
    if who == 'boss' and breaks == true then
        rocksHitBy(run, casting.command, x, z, casting.fx, casting.fz)
    elseif who == 'boss' and type(breaks) == 'table' and breaks[moveName[casting.command]] ~= nil then
        rocksHitBy(run, casting.command, x, z, casting.fx, casting.fz, breaks[moveName[casting.command]])
    end

    hold(actor, false)
end

local function pickBasic(run)
    local weights = run.phase <= 2 and run.cfg.basicWeights.before or run.cfg.basicWeights.after
    local total = 0
    for _, weight in pairs(weights) do total = total + weight end

    local roll = math.random() * total
    for _, name in ipairs({ 'wheel', 'downburst', 'slipstream' }) do
        local weight = weights[name] or 0
        if roll < weight then return basicCommand[name] end

        roll = roll - weight
    end

    return cmd.DOWNBURST
end

-- Before Aerial Blast she lands at an edge point facing the centre and anyone
-- with a standing monolith between them and her is passed over; the monolith
-- loses a tier. Landing spots: rock (close behind the monolith nearest the
-- party, facing the party), edge (N, E, S or W), target (by her target).
-- Her model is not hidden while aloft: the m851 mode bits are not mapped.
local function takeOff(run, boss)
    hold(boss, true)
    boss:setAttackable(false, true)
    boss:setTargetable(false)
    boss:playAction(cmd.TAKEOFF, anim.TAKEOFF, 0, 1)
end

local function land(boss, x, z, fx, fz)
    boss:warp(x, centre.y, z, bahamut.utils.faceRotation(x, z, fx, fz))
    boss:playAction(cmd.LAND, anim.LAND, 0, 1)
end

local function mistral(run, boss, forceKind, forceSpot)
    local cfg = run.cfg
    local kind, spot, jumpRock = nil, nil, 0
    if run.phase <= 2 then
        kind, spot = cfg.edgeMistral, cfg.songSpot or 'edge'
    elseif cfg.rotation == 'random' then
        -- After Aerial Blast: a Shriek from the edge first, then either at random [web].
        local n = run.mistralCount
        run.mistralCount = n + 1
        if n == 0 or math.random() < 0.5 then kind, spot = 'shriek', 'edge' else kind, spot = 'song', 'target' end
    else
        local n = run.mistralCount
        run.mistralCount = n + 1
        if cfg.shriekAfter and n % 2 == 1 then kind, spot = 'shriek', 'edge' else kind, spot = 'song', 'target' end
    end

    kind = forceKind or kind
    spot = forceSpot or spot
    local target = targetOf(run, boss)
    local jx, jz, fx, fz
    if spot == 'rock' then
        local px, pz = partyCentroid(run)
        local i, rx, rz = nil, nil, nil
        if px ~= nil then i, rx, rz = nearestRock(run, px, pz) end

        if i ~= nil then
            local dx, dz = rx - px, rz - pz
            local d = math.sqrt(dx * dx + dz * dz)
            if d < 0.5 then
                dx, dz = rx - centre.x, rz - centre.z
                d = math.sqrt(dx * dx + dz * dz)
            end

            if d < 0.01 then dx, dz, d = 1, 0, 1 end

            jx, jz = clampArena(rx + dx / d * rockJumpGap, rz + dz / d * rockJumpGap, edgeRadius)
            fx, fz = px, pz
            jumpRock = i
        else
            spot = 'edge'
        end
    end

    if spot == 'target' then
        if target == nil then return false end

        local dx, dz = centre.x - target.positionX, centre.z - target.positionZ
        local d = math.sqrt(dx * dx + dz * dz)
        if d < 0.5 then dx, dz, d = 1, 0, 1 end

        jx, jz = clampArena(target.positionX + dx / d * 5, target.positionZ + dz / d * 5, edgeRadius)
        fx, fz = target.positionX, target.positionZ
    elseif spot == 'edge' then
        local i = run.edgeTurn % #edges + 1
        if cfg.edgeRandom then i = math.random(#edges) end

        run.edgeTurn = i
        jx, jz, fx, fz = centre.x + edges[i][1], centre.z + edges[i][2], centre.x, centre.z
    end

    local timing = cfg.jumpTiming and cfg.jumpTiming[spot] or { 1, 1, nil }
    local hit = timing[3] or castSeconds[kind]
    run.jump =
    {
        x = jx,
        z = jz,
        fx = fx,
        fz = fz,
        kind = kind,
        rock = jumpRock,
        hit = hit,
        shelter = run.phase <= 2,
    }
    takeOff(run, boss)
    after(run, timing[1], 'mistralLand')
    after(run, timing[1] + timing[2], 'mistralReady')
    setBusy(run, math.max(6, timing[1] + timing[2] + hit + 1))
    return true
end

function steps.mistralLand(run)
    local boss = mob(run, run.bossId)
    local jump = run.jump
    if boss ~= nil and jump ~= nil then land(boss, jump.x, jump.z, jump.fx, jump.fz) end
end

function steps.mistralReady(run)
    local boss = mob(run, run.bossId)
    local jump = run.jump
    if boss == nil or jump == nil then return end

    boss:setAttackable(true)
    boss:setTargetable(true)
    jump.command = jump.kind == 'song' and cmd.SONG or cmd.SHRIEK
    boss:playAction(jump.command, anim.READY, text.READIES, 1)
    after(run, jump.hit, 'mistralHit')
end

function steps.mistralHit(run)
    local boss = mob(run, run.bossId)
    local jump = run.jump
    run.jump = nil
    if boss == nil or jump == nil then return end

    local x, z = boss.positionX, boss.positionZ
    local exclude = {}
    for _, player in ipairs(run.content:livePlayers(run.area)) do
        if jump.shelter and sheltered(run, x, z, player) then
            exclude[player.actorId] = true
        elseif jump.command == cmd.SONG and
            not inCone(x, z, jump.fx, jump.fz, player.positionX, player.positionZ, songRadius, run.cfg.songDegrees) then
            exclude[player.actorId] = true
        end
    end

    fire(run, boss, jump.command, x, z, bahamut.utils.faceRotation(x, z, jump.fx, jump.fz), exclude)
    if jump.rock > 0 then
        damageRock(run, jump.rock)
    elseif jump.command == cmd.SONG then
        -- Song takes half a tier from each of the two standing monoliths nearest her.
        if run.phase < 3 then
            local near = {}
            for i, rock in ipairs(run.rocks) do
                if rockStanding(rock) then near[#near + 1] = { i, dist(x, z, rockX(i), rockZ(i)) } end
            end

            table.sort(near, function(a, b) return a[2] < b[2] end)
            for k = 1, math.min(2, #near) do damageRock(run, near[k][1], 0.5) end
        end
    else
        rocksHitBy(run, jump.command, x, z, jump.fx, jump.fz)
    end

    hold(boss, false)
end

-- rock: Razor Plumes that drift about the monoliths and burst by the nearest
-- one, breaking a tier. mobile: plumes from the outer ring that go for the
-- party. Either way a plume bursts (Featherlance, circle 8) when its time is
-- up [web]. Two plumes a second, Plumage before each batch [DESIGN].
local function waveActive(run)
    return run.wave ~= nil
end

local function startWave(run, kind, batches, life)
    if waveActive(run) then return false end

    if type(batches) ~= 'table' then batches = { batches } end

    -- A slot's last occupant goes before the slot is spawned again.
    for _, plume in pairs(run.plumes) do despawn(run, plume.id) end

    run.plumes = {}
    run.wave = { kind = kind, life = life, n = 0, total = 0 }
    run.lastPlumageAt = run.t
    local at = 0
    for _, count in ipairs(batches) do
        after(run, at, 'plumageBatch', count)
        at = at + math.ceil(count / 2) + 1 + 5
        run.wave.total = run.wave.total + count
    end

    return true
end

local function clearWave(run)
    for _, plume in pairs(run.plumes) do despawn(run, plume.id) end

    run.plumes = {}
    cancel(run, 'plumageBatch')
    cancel(run, 'spawnPlume')
    cancel(run, 'plumeGone')
    run.wave = nil
end

function steps.plumageBatch(run, count)
    local boss = mob(run, run.bossId)
    if boss ~= nil then boss:playAction(cmd.PLUMAGE, anim.PLUMAGE, 0, 1) end

    for k = 1, count do after(run, 1 + math.floor((k - 1) / 2), 'spawnPlume') end
end

function steps.spawnPlume(run)
    local wave = run.wave
    if wave == nil then return end

    local n = wave.n + 1
    wave.n = n
    local plume = spawnInto(run, run.cfg.spawns.plumes[n])
    if plume == nil then return end

    local angle = (n - 1) / wave.total * 2 * math.pi
    local x, z, rock
    if wave.kind == 'rock' then
        rock = (n - 1) % #rockOffsets + 1
        x, z = rockX(rock) + math.cos(angle) * 3, rockZ(rock) + math.sin(angle) * 3
    else
        x, z = centre.x + math.cos(angle) * plumeRing, centre.z + math.sin(angle) * plumeRing
    end

    plume:warp(x, centre.y, z, bahamut.utils.faceRotation(x, z, centre.x, centre.z))
    run.plumes[n] = { id = plume.actorId, at = run.t, kind = wave.kind, moveAt = 0 }
    if wave.kind == 'rock' then
        -- They stand by their monolith and never fight back; hittable at once.
        plume:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, 1)
        plume:setMobMod(bahamut.mobModifier.FREE_FOR_ALL, 1)
    else
        plume:changeState(bahamut.actorState.ACTIVE)
        local target = randomPlayer(run)
        if target ~= nil then plume:engage(target.actorId) end
    end
end

local function burstPlume(run, n)
    local record = run.plumes[n]
    record.burst = true
    local plume = mob(run, record.id)
    if plume == nil then return end

    holdStill(plume)
    if record.kind == 'rock' then plume:changeState(bahamut.actorState.ACTIVE) end

    fire(run, plume, cmd.LANCE, plume.positionX, plume.positionZ)
    -- A burst chips the monolith it has drifted up to, if any.
    local rock, rx, rz = nearestRock(run, plume.positionX, plume.positionZ)
    if rock ~= nil and dist(plume.positionX, plume.positionZ, rx, rz) <= lanceRadius then damageRock(run, rock) end

    after(run, 2, 'plumeGone', n)
end

function steps.plumeGone(run, n)
    local record = run.plumes[n]
    if record ~= nil and not record.gone then
        record.gone = true
        despawn(run, record.id)
    end
end

local function plumesTick(run)
    local wave = run.wave
    if wave == nil then return end

    local open = 0
    for n, record in pairs(run.plumes) do
        local plume = mob(run, record.id)
        if plume ~= nil then record.seen = true end

        local age = run.t - record.at
        if record.burst or record.gone then
            -- Burst or gone: no longer open.
        elseif plume == nil then
            -- A spawn reaches the live mobs a tick late; a plume seen once and then gone is down.
            if not record.seen and age < 3 then open = open + 1 end
        else
            open = open + 1
            -- An inert plume goes active once hit, as Ifrit's nails; passive monsters show no effects.
            if record.kind == 'rock' and not record.active and plume:getHP() < plume:getMaxHP() then
                record.active = true
                plume:changeState(bahamut.actorState.ACTIVE)
            end

            if age >= wave.life then
                burstPlume(run, n)
            elseif record.kind == 'rock' and not record.going and age >= wave.life - plumeGoto then
                -- A monolith plume flies to the nearest standing pillar to burst there [web].
                record.going = true
                local rock, rx, rz = nearestRock(run, plume.positionX, plume.positionZ)
                if rock ~= nil then
                    local dx, dz = plume.positionX - rx, plume.positionZ - rz
                    local d = math.max(0.01, math.sqrt(dx * dx + dz * dz))
                    record.gx, record.gz = rx + dx / d * plumeAtRock, rz + dz / d * plumeAtRock
                    plume:moveTo(record.gx, centre.y, record.gz, bahamut.utils.faceRotation(plume.positionX, plume.positionZ, rx, rz))
                else
                    holdStill(plume)
                end
            elseif age >= wave.life - plumeWarn and not record.warned then
                -- It readies its burst so the party can step out [DESIGN].
                record.warned = true
                plume:playAction(cmd.LANCE, anim.READY, text.READIES, 1)
                if not record.going then holdStill(plume) end
            elseif record.going or record.warned then
                -- On its way to its pillar, or warned: no more drifting.
            elseif plume:getHP() < plume:getMaxHP() then
                -- Hit: it holds still so the party can finish it [DESIGN].
                if not record.still then
                    record.still = true
                    holdStill(plume)
                end
            elseif record.kind == 'rock' and run.t >= record.moveAt then
                -- Monolith plumes drift about the arena, a new spot every few seconds [DESIGN].
                local angle, radius = math.random() * 2 * math.pi, math.sqrt(math.random()) * plumeRing
                local x, z = centre.x + math.cos(angle) * radius, centre.z + math.sin(angle) * radius
                plume:moveTo(x, centre.y, z, bahamut.utils.faceRotation(plume.positionX, plume.positionZ, x, z))
                record.moveAt = run.t + 2 + math.random() * 5
            end
        end
    end

    if open == 0 and wave.n >= wave.total then
        run.wave = nil
    end
end

-- Aerial Blast [video 3:49-4:41.5; web: the damage by pillars left]
local function startAerialPrep(run)
    local cfg = run.cfg
    run.phase = 2
    run.aerialAt = 0
    if cfg.rotation == 'random' then
        -- No more Songs or small waves; the big one comes on the Plumage cadence [video 3:11 to 3:49].
        run.nextSongAt = math.huge
        run.plumesAt = 0
        run.bigWave = 0
        run.bigWaveAt = math.max(run.t + cfg.bigWaveMin, (run.lastPlumageAt or -1e9) + cfg.bigWaveAfter)
        return
    end

    clearWave(run)
    startWave(run, 'rock', cfg.aerialPlumes, cfg.plumeLife)
end

local function curveAt(curve, x)
    if x >= curve[1][1] then return curve[1][2] end

    for k = 2, #curve do
        local a, b = curve[k - 1], curve[k]
        if x >= b[1] then return b[2] + (a[2] - b[2]) * (x - b[1]) / (a[1] - b[1]) end
    end

    return curve[#curve][2]
end

-- She lands in the centre, inside the ring of monoliths [web; video 4:35 "among the rocks"].
local function aerialBlast(run, boss)
    run.aerialAt = -1
    run.aerialScale = curveAt(run.cfg.aerialCurve, tiersLeft(run))
    takeOff(run, boss)
    after(run, 1, 'aerialLand')
    after(run, 2, 'aerialReady')
    setBusy(run, 8)
end

function steps.aerialLand(run)
    local boss = mob(run, run.bossId)
    local fx, fz = partyCentroid(run)
    if fx == nil or dist(fx, fz, centre.x, centre.z) < 0.5 then fx, fz = centre.x, centre.z + 1 end

    if boss ~= nil then land(boss, centre.x, centre.z, fx, fz) end
end

function steps.aerialReady(run)
    local boss = mob(run, run.bossId)
    if boss == nil then return end

    boss:setTargetable(true)
    boss:playAction(cmd.AERIAL, anim.READY, text.READIES, 1)
    after(run, castSeconds.aerial, 'aerialHit')
end

-- A standing monolith between Garuda and a player shelters them completely
-- [DESIGN; the 1.22 guides disagree].
function steps.aerialHit(run)
    local cfg = run.cfg
    local boss = mob(run, run.bossId)
    if boss ~= nil then
        local exclude = {}
        for _, player in ipairs(run.content:livePlayers(run.area)) do
            if sheltered(run, boss.positionX, boss.positionZ, player) then exclude[player.actorId] = true end
        end

        fire(run, boss, cmd.AERIAL, boss.positionX, boss.positionZ, nil, exclude)
        boss:setAttackable(true)
        boss:setTargetable(true)
        hold(boss, false)
    end

    collapseRocks(run)
    clearWave(run)
    setBusy(run, 4)
    local hp = boss and math.floor(boss:getHP() * 1000 / math.max(boss:getMaxHP(), 1)) or 0
    if cfg.rotation == 'random' then
        if cfg.finalAt and hp < cfg.finalAt then
            -- Straight to the final patterns [video: 34 % here, warped air 13 s later].
            run.phase = 4
            run.pattern = 0
            run.nextPatternAt = run.t + cfg.finalDelay
        else
            run.phase = 3
            run.nextJumpAt = run.t + cfg.jumpFirst
            run.mistralCount = 0
        end

        run.nextBasicAt = run.t + 6
        return
    end

    run.phase = 3
    hpLock(run, boss, cfg.finalHold and cfg.finalAt or 0)
    run.nextMoveAt = run.t + 6
    if cfg.windAfterAerial then garuda.setWind(run, 'west', 0) end
end

-- Wind columns placed per pattern; a column is on while its mode bit is.
-- Whoever stands in an active one is hit every windTick s: Great Whirlwind
-- for a whirlwind (circle 7), Eye of the Storm for the typhoon (everything
-- between its eye and 44). No pull: Eye of the Storm only hits [DESIGN].
--   west    column 1 on the centre, typhoon
--   south   column 1 on the centre, pulsing; 2-4 circling clockwise 14 out
--   mirage  1 and 2 by Garuda's side pocket (pulsing), 3 on the centre, 4 opposite
local function ensureWinds(run)
    if run.windsUp then return end

    run.windsUp = true
    for i, name in ipairs(run.cfg.spawns.winds) do
        local wind = spawnHelper(run, name)
        if wind ~= nil then
            wind:changeState(bahamut.actorState.ACTIVE)
            run.winds[i] = { id = wind.actorId, mode = 0, nextHit = 0 }
        end
    end
end

local function windSpot(run, i, ahead)
    if run.windMode == 'south' and i > 1 then
        local turn = (run.t + (ahead or 0) - run.windSince) / run.cfg.southPeriod * 2 * math.pi
        local angle = (i - 2) / 3 * 2 * math.pi + turn
        return centre.x + math.sin(angle) * southRadius, centre.z - math.cos(angle) * southRadius
    elseif run.windMode == 'mirage' then
        if i == 1 then return centre.x + run.windSide * 12, centre.z - 12 end

        if i == 2 then return centre.x + run.windSide * 12, centre.z + 12 end

        if i == 4 then return centre.x - run.windSide * 17, centre.z end
    end

    return centre.x, centre.z
end

local function windWanted(run, i)
    local mode = run.windMode
    if mode == nil then return 0 end

    local cfg = run.cfg
    local pulse = (run.t - run.windSince) % cfg.pulsePeriod < cfg.pulseOn
    if mode == 'west' then return i == 1 and windTyphoon or 0 end

    if mode == 'south' then return (i ~= 1 or pulse) and windTornado or 0 end

    if mode == 'mirage' then return (i > 2 or pulse) and windTornado or 0 end

    return 0
end

local function windPlace(run, force)
    for i, record in pairs(run.winds) do
        local wind = mob(run, record.id)
        if wind ~= nil then
            local x, z = windSpot(run, i)
            if force or dist(wind.positionX, wind.positionZ, x, z) > 0.5 then
                wind:warp(x, centre.y, z, 0)
            end
        end
    end
end

function garuda.setWind(run, mode, windSide)
    ensureWinds(run)
    run.windMode = mode
    run.windSide = windSide or 1
    run.windSince = run.t
    local final = mode == 'west' and run.phase == 4
    run.eyeInner = final and run.cfg.eyeInnerFinal or run.cfg.eyeInner
    run.eyeScale = final and run.cfg.eyeFinalScale or nil
    windPlace(run, true)
end

local function windTick(run)
    if not run.windsUp then return end

    if run.windMode ~= nil then windPlace(run, false) end

    for i, record in pairs(run.winds) do
        local wind = mob(run, record.id)
        if wind ~= nil then
            local want = windWanted(run, i)
            if want ~= record.mode then
                record.mode = want
                wind:setSubStatMode(want)
                wind:playAction(0, anim.COMMIT, 0, 1)
                -- A column that just came on waits before it hits: time to step out [DESIGN].
                record.nextHit = run.t + windArm
            end

            if want ~= 0 and run.t >= record.nextHit then
                local hit = false
                if want == windTyphoon then
                    if countWithin(run, centre.x, centre.z, run.eyeInner, eyeOuter) > 0 then
                        local exclude = {}
                        for _, player in ipairs(run.content:livePlayers(run.area)) do
                            if dist(player.positionX, player.positionZ, centre.x, centre.z) < run.eyeInner then
                                exclude[player.actorId] = true
                            end
                        end

                        fire(run, wind, cmd.EYE, centre.x, centre.z, nil, exclude)
                        hit = true
                    end
                elseif countWithin(run, wind.positionX, wind.positionZ, 0, whirlwindRadius) > 0 then
                    fire(run, wind, cmd.WHIRLWIND, wind.positionX, wind.positionZ)
                    hit = true
                end

                if hit then record.nextHit = run.t + run.cfg.windTick end
            end
        end
    end
end

local function clonesUp(run)
    return actorOf(run, 'suparna') ~= nil or actorOf(run, 'chirada') ~= nil
end

-- Suparna resists magic, Chirada physical attacks [web; DESIGN: how much].
-- They form with no enmity and go for whoever builds it on them, and move
-- every cloneAct s. Not needed for the clear; gone when Garuda dies.
local function spawnClones(run, sx, sz, kx, kz)
    local cfg = run.cfg
    local list =
    {
        { 'suparna', cfg.spawns.suparna, sx, sz, bahamut.modifier.MAGIC_DAMAGE_TAKEN_DOWN },
        { 'chirada', cfg.spawns.chirada, kx, kz, bahamut.modifier.PHYSICAL_DAMAGE_TAKEN_DOWN },
    }
    for _, entry in ipairs(list) do
        local old = run.clones[entry[1]]
        if old ~= nil then despawn(run, old.id) end

        run.clones[entry[1]] = nil
        local clone = spawnInto(run, entry[2])
        if clone ~= nil then
            clone:warp(entry[3], centre.y, entry[4], bahamut.utils.faceRotation(entry[3], entry[4], centre.x, centre.z))
            clone:setMod(entry[5], cfg.cloneResist)
            clone:clearAutoAttacks()
            clone:addAutoAttack(cmd.AUTO, anim.AUTO, cfg.cloneAutoPotency, 1)
            clone:changeState(bahamut.actorState.ACTIVE)
            run.clones[entry[1]] = { id = clone.actorId, nextAct = run.t + randRange(cfg.cloneAct) }
        end
    end

    run.clonesOpen = true
    run.cloneAt = run.t
    run.converged = false
    run.converging = false
end

function steps.mirageForm(run, mirageSide)
    if clonesUp(run) then return end

    if run.cfg.patternWarp == false then
        -- Suparna north-east, Chirada south-east of the centre [video 4:55-4:58; distance DESIGN].
        spawnClones(run, centre.x + mirageDiagonal, centre.z - mirageDiagonal, centre.x + mirageDiagonal,
            centre.z + mirageDiagonal)
        return
    end

    spawnClones(run, centre.x + mirageSide * side, centre.z + 7, centre.x + mirageSide * side, centre.z - 7)
end

-- The Satin Plume goes for the player farthest from the centre and, once
-- armed, lets Thermal Tumult go (sleep, circle 5) on whoever it reaches; it
-- is gone after that or after satinLife s [web; DESIGN timings].
local function spawnSatin(run)
    if run.satin ~= nil then despawn(run, run.satin.id) end

    run.satin = nil
    local satin = spawnInto(run, run.cfg.spawns.satin)
    if satin == nil then return end

    local x, z = centre.x + satinSpawn[1], centre.z + satinSpawn[2]
    satin:warp(x, centre.y, z, bahamut.utils.faceRotation(x, z, centre.x, centre.z))
    satin:setMobMod(bahamut.mobModifier.NO_AUTO_ATTACK, 1)
    satin:changeState(bahamut.actorState.ACTIVE)
    local target = farthestFromCentre(run)
    if target ~= nil then satin:engage(target.actorId) end

    run.satin = { id = satin.actorId, at = run.t, open = true }
end

local function satinTick(run)
    local record = run.satin
    if record == nil or not record.open then return end

    local satin = mob(run, record.id)
    if satin == nil then
        record.open = false
        return
    end

    local age = run.t - record.at
    if age >= run.cfg.satinArm and countWithin(run, satin.positionX, satin.positionZ, 0, tumultRadius) > 0 then
        holdStill(satin)
        fire(run, satin, cmd.TUMULT, satin.positionX, satin.positionZ)
        record.open = false
        after(run, 3, 'satinGone')
    elseif age >= run.cfg.satinLife then
        record.open = false
        after(run, 1, 'satinGone')
    end
end

function steps.satinGone(run)
    if run.satin ~= nil then despawn(run, run.satin.id) end

    run.satin = nil
end

local function finalPattern(run, pick)
    local cfg = run.cfg
    local boss = mob(run, run.bossId)
    run.lastPattern = pick
    run.patternRun = pick == 2 and 0 or run.patternRun + 1
    run.pattern = pick
    run.nextPatternAt = math.huge
    if pick == 1 then
        garuda.setWind(run, 'west', 0)
        if boss ~= nil and cfg.patternWarp ~= false then boss:warp(centre.x, centre.y, centre.z, boss.rotation or 0) end

        if not clonesUp(run) then
            spawnClones(run, centre.x - 8, centre.z, centre.x + 8, centre.z)
        end
    elseif pick == 2 then
        garuda.setWind(run, 'south', 0)
        if boss ~= nil and cfg.patternWarp ~= false then
            boss:warp(centre.x + side, centre.y, centre.z, bahamut.utils.faceRotation(centre.x + side, centre.z, centre.x, centre.z))
        end

        run.southAt = run.t
        spawnSatin(run)
        startWave(run, 'mobile', cfg.plumeWave, cfg.satinPlumeLife)
    else
        local mirageSide = math.random() < 0.5 and -1 or 1
        garuda.setWind(run, 'mirage', mirageSide)
        run.content:sendLine(run.area, text.WARPED_AIR)
        if boss ~= nil and cfg.patternWarp ~= false then
            local x = centre.x + mirageSide * side
            boss:warp(x, centre.y, centre.z, bahamut.utils.faceRotation(x, centre.z, centre.x, centre.z))
        end

        if not clonesUp(run) then after(run, cfg.mirageDelay or 0, 'mirageForm', mirageSide) end
    end
end

local function startFinal(run, boss)
    clearWave(run)
    run.phase = 4
    hpLock(run, boss, 0)
    if run.cfg.patternSpan then
        run.pattern = 0
        run.nextPatternAt = run.t
        return
    end

    finalPattern(run, math.random(1, 3))
end

-- With patternSpan: any of the three at random, repeats allowed, a new roll
-- every patternSpan s. Without: no immediate repeat, at most cloneRunMax
-- mirage patterns in a row, the next once the adds are down.
local function finalTick(run)
    local cfg = run.cfg
    if cfg.patternSpan then
        if run.t >= run.nextPatternAt and not isBusy(run) then
            local pick = run.pattern == 0 and cfg.finalFirst or math.random(1, 3)
            finalPattern(run, pick)
            run.nextPatternAt = run.t + cfg.patternSpan
        end

        return
    end

    if run.pattern == 2 then
        if not (run.satin and run.satin.open) and not waveActive(run) and run.nextPatternAt == math.huge then
            run.nextPatternAt = math.max(run.t, run.southAt + cfg.southSpan)
        end
    elseif run.pattern == 1 or run.pattern == 3 then
        if not run.clonesOpen and run.nextPatternAt == math.huge then
            run.nextPatternAt = run.t + randRange(cfg.cloneGap)
        end
    end

    if run.t >= run.nextPatternAt and not isBusy(run) then
        local pick = 2
        if run.patternRun < cfg.cloneRunMax then
            local choices = {}
            for k = 1, 3 do
                if k ~= run.lastPattern then choices[#choices + 1] = k end
            end

            pick = choices[math.random(#choices)]
        end

        finalPattern(run, pick)
    end
end

-- With cloneConverge a number, the mirages meet Garuda at the centre after
-- that many s for three Mistral Shrieks [1.22 guides].
local function clonesTick(run)
    if not run.clonesOpen then return end

    local cfg = run.cfg
    for _, who in ipairs({ 'suparna', 'chirada' }) do
        local record = run.clones[who]
        if record ~= nil and actorOf(run, who) == nil and not record.down then
            -- The corpse goes so the slot can form again.
            record.down = true
            after(run, 3, 'cloneGone', who)
        end
    end

    if not clonesUp(run) then
        run.clonesOpen = false
        return
    end

    if not run.converging then
        local forced = cfg.cloneMove and basicCommand[cfg.cloneMove] or nil
        for _, who in ipairs({ 'suparna', 'chirada' }) do
            local record = run.clones[who]
            if record ~= nil and actorOf(run, who) ~= nil and run.t >= record.nextAct then
                basicSpecial(run, who, forced)
                record.nextAct = run.t + randRange(cfg.cloneAct)
            end
        end
    end

    local converge = cfg.cloneConverge or (run.forceConverge and 0) or nil
    if converge and not run.converged and run.t - run.cloneAt >= converge and not isBusy(run) and
        run.casting.boss == nil then
        run.converged = true
        run.converging = true
        run.forceConverge = false
        local spots = { boss = { centre.x, centre.z }, suparna = { centre.x - 4, centre.z }, chirada = { centre.x + 4, centre.z } }
        for who, spot in pairs(spots) do
            local actor = actorOf(run, who)
            if actor ~= nil then
                hold(actor, true)
                actor:warp(spot[1], centre.y, spot[2], actor.rotation or 0)
                actor:playAction(cmd.SHRIEK, anim.READY, text.READIES, 1)
            end
        end

        after(run, castSeconds.shriek, 'convergeHit')
        setBusy(run, castSeconds.shriek + 2)
    end
end

function steps.cloneGone(run, who)
    local record = run.clones[who]
    if record ~= nil and record.down then
        despawn(run, record.id)
        run.clones[who] = nil
    end
end

function steps.convergeHit(run)
    for _, who in ipairs({ 'boss', 'suparna', 'chirada' }) do
        local actor = actorOf(run, who)
        if actor ~= nil then
            fire(run, actor, cmd.SHRIEK, actor.positionX, actor.positionZ)
            hold(actor, false)
        end
    end

    run.converging = false
end

-- Normal: three basics, a Mistral jump and a plume wave in turn every moveGap
-- s [video: the pattern; DESIGN: the cycle and the spacing]. A plume wave holds
-- the rotation.
local function nextMove(run, boss)
    local cfg = run.cfg
    if waveActive(run) then return end

    local slot = run.rotationTurn % 5 + 1
    local started
    if slot <= 3 then
        started = basicSpecial(run, 'boss')
    elseif slot == 4 then
        started = mistral(run, boss)
    elseif run.phase == 1 then
        started = startWave(run, 'rock', cfg.plumeWave, cfg.plumeLife)
    else
        started = startWave(run, 'mobile', cfg.plumeWave, cfg.mobilePlumeLife)
    end

    if started then
        run.rotationTurn = run.rotationTurn + 1
        run.nextMoveAt = math.max(run.t + cfg.moveGap, run.busyUntil + 1)
    end
end

local function hpPermille(boss)
    return math.floor(boss:getHP() * 1000 / math.max(boss:getMaxHP(), 1))
end

-- Hard: basics on their own random timer; Songs, plume waves, jumps and phase
-- changes on theirs. Nothing waits for plume waves [video].
local function hardTick(run, boss, hp)
    local cfg = run.cfg
    local free = not isBusy(run) and run.casting.boss == nil

    if run.phase == 1 then
        if hp <= cfg.aerialAt then
            startAerialPrep(run)
        elseif free and run.t >= run.nextSongAt then
            if mistral(run, boss) then
                run.nextSongAt = run.t + cfg.songEvery
                run.plumesAt = run.t + cfg.plumesAfterSong
                free = false
            end
        end

        if run.phase == 1 and run.plumesAt > 0 and run.t >= run.plumesAt and not waveActive(run) then
            run.plumesAt = 0
            startWave(run, 'rock', cfg.plumeWave, cfg.plumeLife)
        end
    end

    if run.phase == 2 then
        if run.aerialAt == 0 and hp <= cfg.aerialForceAt and free then
            clearWave(run)
            aerialBlast(run, boss)
            return
        end

        if run.aerialAt > 0 and run.t >= run.aerialAt and free then
            aerialBlast(run, boss)
            return
        end

        if run.aerialAt == 0 then
            if run.bigWave == 0 and run.t >= run.bigWaveAt and not waveActive(run) then
                run.bigWave = 1
                startWave(run, 'rock', cfg.aerialPlumes, cfg.plumeLife)
            elseif run.bigWave == 1 and not waveActive(run) then
                run.aerialAt = run.t + cfg.aerialLead
            end
        end

        if run.aerialAt < 0 then return end
    end

    if run.phase == 3 then
        if hp <= cfg.finalAt and free then
            startFinal(run, boss)
            return
        end

        if free and run.t >= run.nextJumpAt then
            if mistral(run, boss) then
                run.nextJumpAt = run.t + cfg.jumpEvery
                run.plumesAt = run.t + cfg.plumesAfterJump
                free = false
            end
        end

        if run.plumesAt > 0 and run.t >= run.plumesAt and not waveActive(run) then
            run.plumesAt = 0
            startWave(run, 'mobile', cfg.plumeWave, cfg.mobilePlumeLife)
        end
    end

    if run.phase == 4 then
        finalTick(run)
    end

    if free and not isBusy(run) and run.t >= run.nextBasicAt then
        if basicSpecial(run, 'boss', pickBasic(run)) then
            run.nextBasicAt = run.t + randTri(cfg.basicGap)
        end
    end
end

local function cycleTick(run, boss, hp)
    local cfg = run.cfg
    if run.phase == 1 and hp <= cfg.aerialAt and not isBusy(run) then
        startAerialPrep(run)
        return
    end

    if run.phase == 2 then
        if run.aerialAt > 0 and run.t >= run.aerialAt and not isBusy(run) then
            aerialBlast(run, boss)
        elseif run.aerialAt == 0 and not waveActive(run) then
            run.aerialAt = run.t + cfg.aerialLead
        end

        return
    end

    if run.phase == 3 and cfg.finalAt and hp <= cfg.finalAt and not isBusy(run) and not waveActive(run) then
        startFinal(run, boss)
        return
    end

    if run.phase == 4 then
        finalTick(run)
    end

    if not isBusy(run) and run.t >= run.nextMoveAt then
        nextMove(run, boss)
    end
end

-- GM requests (!garuda): run on the next tick, whatever the phase
function garuda.request(request)
    garuda.requests[#garuda.requests + 1] = request
end

-- !garuda pull: the caller Garuda engages on the next tick of a fight not yet pulled.
function garuda.requestPull(actorId)
    garuda.pullTargetId = actorId
end

function garuda.takeRequests()
    local requests = garuda.requests
    garuda.requests = {}
    return requests
end

local function debugMove(run, boss, what)
    local cfg = run.cfg
    if not boss:isEngaged() then
        local player = randomPlayer(run)
        if player ~= nil then boss:engage(player.actorId) end
    end

    if what == 'wheel' then
        basicSpecial(run, 'boss', cmd.WHEEL)
    elseif what == 'slipstream' then
        basicSpecial(run, 'boss', cmd.SLIPSTREAM)
    elseif what == 'downburst' then
        basicSpecial(run, 'boss', cmd.DOWNBURST)
    elseif what == 'song' then
        mistral(run, boss, 'song', run.phase <= 2 and (cfg.songSpot or 'edge') or 'target')
    elseif what == 'shriek' then
        mistral(run, boss, 'shriek', 'edge')
    elseif what == 'plumes' then
        clearWave(run)
        startWave(run, run.phase == 1 and 'rock' or 'mobile', cfg.plumeWave,
            run.phase == 1 and cfg.plumeLife or cfg.mobilePlumeLife)
    elseif what == 'aerial' then
        if run.phase == 1 then
            startAerialPrep(run)
            if cfg.rotation == 'random' then run.bigWaveAt = run.t end
        else
            clearWave(run)
            aerialBlast(run, boss)
        end
    elseif what == 'final' then
        startFinal(run, boss)
    elseif what == 'west' then
        finalPattern(run, 1)
    elseif what == 'south' then
        finalPattern(run, 2)
    elseif what == 'mirage' then
        finalPattern(run, 3)
    elseif what == 'converge' then
        run.forceConverge = true
        run.converged = false
    elseif what == 'nowind' then
        run.windMode = nil
    elseif what == 'rockhit' then
        for i = 1, #run.rocks do damageRock(run, i) end
    end
end

local function runRequests(run, boss)
    for _, request in ipairs(garuda.takeRequests()) do
        if request.damageTakenUp ~= nil then
            boss:setMod(bahamut.modifier.DAMAGE_TAKEN_UP, request.damageTakenUp)
        elseif request.hp ~= nil then
            boss:setHP(math.max(1, math.floor(boss:getMaxHP() * request.hp / 1000)))
        elseif request.move ~= nil then
            run.busyUntil = 0
            debugMove(run, boss, request.move)
        end
    end
end

-- A move's amount is its catalog potency (magnitude per 1000 for wind magic,
-- percent of a weapon skill for the physical ones) times the running version's
-- scale for that move.
function garuda.magnitude(caster, params, move, extra)
    local run = Content.actorRun(caster.actorId)
    local scale = 1
    if run ~= nil then
        scale = run.cfg.damageScale * (run.cfg.moveScale[move] or 1)
    end

    return math.floor(params.basePotency * scale * (extra or 1))
end

-- Whether the caster's last move passes over this target: sheltered behind a
-- monolith, outside the version's Song cone or inside the eye of the storm.
function garuda.spares(caster, target)
    local run = Content.actorRun(caster.actorId)
    local exclude = run and run.exclude[caster.actorId]
    return exclude ~= nil and target ~= nil and exclude[target.actorId] == true
end

function garuda.aerialScale(caster)
    local run = Content.actorRun(caster.actorId)
    return run and run.aerialScale or 1
end

function garuda.eyeScale(caster)
    local run = Content.actorRun(caster.actorId)
    return run and run.eyeScale or 1
end

-- The move scripts stop finding the run's actors; the run stays until teardown.
local function forgetAll(run)
    for actorId in pairs(run.trackedActorIds or {}) do
        run.content:forgetActor(run, actorId)
    end
end

local function newRun(content, variantName, outcome, owner, area)
    local cfg = garuda.variants[variantName]
    return
    {
        content = content,
        cfg = cfg,
        outcome = outcome,
        owner = owner,
        ownerId = owner.actorId,
        area = area,
        t = 0,
        done = false,
        mobs = {},
        timers = {},
        exclude = {},
        casting = {},
        basicTurn = {},
        rocks = {},
        plumes = {},
        winds = {},
        clones = {},
        bossId = nil,
        phase = 1,
        pulledAt = nil,
        busyUntil = 0,
        nextMoveAt = 0,
        nextBasicAt = 0,
        nextSongAt = math.huge,
        nextJumpAt = math.huge,
        nextPatternAt = math.huge,
        plumesAt = 0,
        aerialAt = 0,
        bigWave = 0,
        bigWaveAt = 0,
        lastPlumageAt = nil,
        mistralCount = 0,
        edgeTurn = 0,
        rotationTurn = 0,
        pattern = 0,
        lastPattern = 0,
        patternRun = 0,
        southAt = 0,
        windMode = nil,
        windSide = 1,
        windSince = 0,
        eyeInner = cfg.eyeInner,
        eyeScale = nil,
        aerialScale = nil,
        clonesOpen = false,
        cloneAt = 0,
        winAt = nil,
        failAt = nil,
    }
end

-- The quest or raid owns the exit; a wipe or the time limit goes to the raid
-- event first so it can show the failure.
local function fail(run, reason)
    forgetAll(run)
    if run.content:raiseFailure(run, run.outcome, run.owner, reason, run.t) then
        return
    end

    run.content:clearRun(run)
    run.outcome.exit(run.area, reason, run.owner)
end

-- Garuda down: everything else goes with her.
local function win(run)
    if run.winAt == nil then
        for actorId in pairs(run.trackedActorIds or {}) do
            if actorId ~= run.bossId then getWorldManager():despawnActor(actorId) end
        end

        forgetAll(run)
        if run.outcome.won ~= nil then
            run.outcome.won(run.owner)
        end
    end

    run.content:raiseWithResend(run, 'winAt', run.outcome.winSignal(run.owner), run.t * tickSeconds)
end

local function runTimers(run)
    for _, timer in ipairs(run.content:takeDueTimers(run, run.t)) do
        steps[timer.fn](run, timer.arg)
    end
end

-- The rocks and the boss wake with the pull; passive helpers show no timelines.
local function runPull(run, boss)
    if not boss:isEngaged() then return false end

    local cfg = run.cfg
    run.pulledAt = run.t
    run.nextMoveAt = run.t + cfg.moveGap
    run.nextBasicAt = run.t + randTri(cfg.basicGap)
    run.nextSongAt = run.t + cfg.songFirst
    if cfg.aerialHold then hpLock(run, boss, cfg.aerialAt) end

    for _, rock in ipairs(run.rocks) do
        local actor = mob(run, rock.id)
        if actor ~= nil then actor:changeState(bahamut.actorState.ACTIVE) end
    end

    return true
end

local function onCreate(content, variantName, outcome, starterPlayer, contentArea, director)
    local run = content:begin(contentArea, newRun(content, variantName, outcome, starterPlayer, contentArea))

    director:addMember(starterPlayer)
    director:addMember(director)

    local cfg = run.cfg
    local boss = spawnInto(run, cfg.spawns.boss)
    if boss == nil then
        fail(run, 'spawn')
        return
    end

    if outcome.started ~= nil then
        outcome.started(starterPlayer)
    end

    run.bossId = boss.actorId
    boss:changeState(bahamut.actorState.ACTIVE)
    -- Content mobs are never leashed to their spawn; the native mob mods refuse IGNORE_SPAWN_LEASH.
    if cfg.damageTakenDown > 0 then boss:setMod(bahamut.modifier.DAMAGE_TAKEN_DOWN, cfg.damageTakenDown) end

    boss:clearAutoAttacks()
    boss:addAutoAttack(cmd.AUTO, anim.AUTO, cfg.autoPotency, 1)

    -- Four monoliths, three tiers each; their rows stand them on the colliders.
    for i, name in ipairs(cfg.spawns.rocks) do
        local rock = spawnHelper(run, name)
        run.rocks[i] = { id = rock and rock.actorId, tiers = 3, hits = 0, chip = 0 }
    end

    director:startContentGroup()
end

local function onUpdate(content, starterPlayer, area)
    if not area then return end

    local run = content:runOf(area)
    if not run or run.done then return end

    run.t = run.t + 1
    run.area = area
    -- The owner's handle from onCreate goes stale when the owner arrives in
    -- the arena; the failure and exit calls need this tick's handle.
    run.owner = starterPlayer
    if run.failAt ~= nil then
        -- The raid event clears the pending entry when it takes the failure.
        if run.outcome.pendingFailure(run.owner) == nil then
            content:clearRun(run)
        elseif (run.t - run.failAt) * tickSeconds >= failFallbackSeconds then
            content:clearRun(run)
            run.outcome.clearFailure(run.owner)
            run.outcome.exit(area, run.failReason, run.owner)
        end

        return
    end

    if run.winAt ~= nil then
        win(run)
        return
    end

    if run.t * tickSeconds >= dutyLimitSeconds then
        fail(run, 'time')
        return
    end

    run.mobs = {}
    for _, entry in ipairs(run.content:listOf(area:getMobs())) do
        if entry then run.mobs[entry.actorId] = entry end
    end

    local boss = mob(run, run.bossId)
    if boss == nil then
        -- Before the pull a missing Garuda is a spawn still reaching the session.
        if run.pulledAt ~= nil then win(run) end

        return
    end

    if run.pulledAt == nil and garuda.pullTargetId ~= nil then
        boss:engage(garuda.pullTargetId)
        garuda.pullTargetId = nil
    end

    if run.pulledAt == nil and not runPull(run, boss) then return end

    -- area:getPlayers() skips a knocked-out player, so an empty roster is a wipe.
    if #run.content:livePlayers(run.area) == 0 then
        fail(run, 'ko')
        return
    end

    runTimers(run)
    runRequests(run, boss)
    rocksTick(run)
    plumesTick(run)
    windTick(run)
    satinTick(run)
    clonesTick(run)

    local hp = hpPermille(boss)
    if run.cfg.rotation == 'random' then
        hardTick(run, boss, hp)
    else
        cycleTick(run, boss, hp)
    end
end

local function onAbort(content, outcome, player, contentArea)
    local run = content:runOf(contentArea)
    if run ~= nil then
        if run.done then return end

        content:clearRun(run)
    end

    outcome.exit(contentArea, 'abort', player)
end

-- The content object of one version. outcome is bahamut.instanceRaid.outcome(key).
function garuda.newContent(variantName, outcome)
    if garuda.variants[variantName] == nil then
        error('garuda: unknown version ' .. tostring(variantName))
    end

    -- Every version shares one name: the owner's newest run counts across them,
    -- so a newer area of any version leaves their older one inert.
    local content = Raid:new({ name = 'garuda' })

    function content.onCreate(starterPlayer, contentArea, director)
        onCreate(content, variantName, outcome, starterPlayer, contentArea, director)
    end

    function content.onUpdate(starterPlayer, area)
        onUpdate(content, starterPlayer, area)
    end

    function content.onAbort(player, contentArea, director)
        onAbort(content, outcome, player, contentArea)
    end

    return content
end

return garuda
