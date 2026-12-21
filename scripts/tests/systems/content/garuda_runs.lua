-----------------------------------
-- Spec: Garuda run bookkeeping
-----------------------------------

dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/enum/modifier.lua')
dofile('scripts/utils/geometry.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/globals/interaction/content.lua')
dofile('scripts/enum/animation.lua')
dofile('scripts/data/instance_raids.lua')
dofile('scripts/globals/instance_raid.lua')
dofile('scripts/instances/quests/The_Howling_Eye/garuda.lua')

local garuda = bahamut.garuda
local runs = bahamut.content.runs
local byActor = bahamut.content.byActor

local function quiet(fields)
    return setmetatable(fields or {}, { __index = function() return function() end end })
end

describe('Garuda runs', function()
    local savedWorldManager

    local function reset()
        for id in pairs(runs) do runs[id] = nil end

        for id in pairs(byActor) do byActor[id] = nil end

        for name in pairs(bahamut.content.newest) do bahamut.content.newest[name] = nil end
    end

    -- A spawned actor takes its ID from the area's slot, so two areas that
    -- share a slot share every actor ID.
    local function newArea(contentAreaId, slotBase)
        local director = quiet()
        return quiet(
            {
                contentAreaId = contentAreaId,
                runId = contentAreaId,
                slotBase = slotBase,
                getContentDirector = function() return director end,
            }), director
    end

    local function enter(content, owner, area, director)
        content.onCreate(owner, area, director)
        return runs[area.runId]
    end

    local outcome = quiet({ pendingFailure = function() return nil end })

    before_each(function()
        reset()
        savedWorldManager = getWorldManager
        rawset(_G, 'getWorldManager', function()
            return quiet(
                {
                    spawnBattleNpcById = function(id, area)
                        return quiet({ actorId = area.slotBase + (id - bahamut.battleNpcSpawn.THE_HOWLING_EYE.GARUDA_1) })
                    end,
                })
        end)
    end)

    after_each(function()
        rawset(_G, 'getWorldManager', savedWorldManager)
        reset()
    end)

    it('lets a stale run end without dropping a later run that reused its actor IDs', function()
        local content = garuda.newContent('normal', outcome)
        local ownerA, ownerB = { actorId = 1 }, { actorId = 2 }
        local areaA, directorA = newArea(10, 5000)
        local areaB, directorB = newArea(11, 5000)
        local areaC, directorC = newArea(12, 6000)

        local runA = enter(content, ownerA, areaA, directorA)
        local bossId = runA.bossId
        local runB = enter(content, ownerB, areaB, directorB)
        assert(runB.bossId == bossId)
        assert(byActor[bossId] == runB)

        -- A's duty is torn down and A starts another; A's run is dropped, B's fight stays indexed.
        content.onDestroy(ownerA, areaA, directorA)
        local runC = enter(content, ownerA, areaC, directorC)
        assert(runs[areaA.runId] == nil)
        assert(runs[areaB.runId] == runB)
        assert(runs[areaC.runId] == runC)
        assert(byActor[bossId] == runB)
        assert(byActor[runC.bossId] == runC)
    end)

    it('aborts a stale run without dropping a later run that reused its actor IDs', function()
        local content = garuda.newContent('normal', outcome)
        local ownerA, ownerB = { actorId = 1 }, { actorId = 2 }
        local areaA, directorA = newArea(10, 5000)
        local areaB, directorB = newArea(11, 5000)

        local runA = enter(content, ownerA, areaA, directorA)
        local runB = enter(content, ownerB, areaB, directorB)

        content.onAbort(ownerA, areaA, directorA)
        assert(runA.done)
        assert(runs[areaA.runId] == nil)
        assert(byActor[runB.bossId] == runB)
    end)

    it('clears a run when its area is torn down after the raid exit, without another tick', function()
        local raidOutcome = bahamut.instanceRaid.outcome('garuda_normal')
        local content = garuda.newContent('normal', raidOutcome)
        local function newOwner(id)
            return quiet(
                {
                    actorId = id,
                    getID = function() return id end,
                    getZone = function() return quiet() end,
                })
        end

        local ownerA, ownerB = newOwner(1), newOwner(2)
        local areaA, directorA = newArea(10, 5000)
        local areaB, directorB = newArea(11, 5000)
        local runA = enter(content, ownerA, areaA, directorA)
        local runB = enter(content, ownerB, areaB, directorB)
        assert(runA.bossId == runB.bossId)

        -- A clears and leaves; the run lives until native tears the area down.
        bahamut.instanceRaid.exit('garuda_normal', areaA, 'clear', ownerA)
        assert(not runA.done and runs[areaA.runId] == runA)

        -- B's fight, which reused A's actor IDs, goes on.
        content.onDestroy(ownerA, areaA, directorA)
        assert(runA.done)
        assert(runs[areaA.runId] == nil)
        assert(runs[areaB.runId] == runB and not runB.done)
        assert(byActor[runB.bossId] == runB)

        -- A torn-down area's tick finds no run and leaves B's alone.
        content.onUpdate(ownerA, areaA)
        assert(runB.t == 0)

        bahamut.instanceRaid.exit('garuda_normal', areaB, 'ko', ownerB, true)
        content.onDestroy(ownerB, areaB, directorB)
        assert(runB.done)
        assert(runs[areaB.runId] == nil)
        assert(byActor[runB.bossId] == nil)
    end)

    it('leaves an older area inert once its owner starts a newer area of any version', function()
        local calls = {}
        local spy = setmetatable({ pendingFailure = function() return nil end },
            {
                __index = function(_, name)
                    return function() calls[#calls + 1] = name end
                end,
            })
        local normal = garuda.newContent('normal', spy)
        local hard = garuda.newContent('hard', spy)
        local owner = { actorId = 1 }
        local other = { actorId = 2 }
        local areaA, directorA = newArea(10, 5000)
        local areaB, directorB = newArea(11, 6000)
        local areaC, directorC = newArea(12, 7000)

        local runA = enter(normal, owner, areaA, directorA)
        local runC = enter(hard, other, areaC, directorC)

        -- The owner's second area belongs to the other version.
        local runB = enter(hard, owner, areaB, directorB)
        assert(runs[areaA.runId] == runA and runs[areaB.runId] == runB)
        assert(runA.ownerId == 1 and runB.ownerId == 1)

        -- Past the time limit the older area would fail the duty; it does nothing.
        runA.t = 100000
        for i = #calls, 1, -1 do calls[i] = nil end

        normal.onUpdate(owner, areaA)
        assert(#calls == 0)
        assert(not runA.done and runA.failAt == nil)

        -- Another owner's run is independent, and the newer run still ticks.
        local ticks = runC.t
        hard.onUpdate(other, areaC)
        assert(runC.t == ticks + 1)
        ticks = runB.t
        hard.onUpdate(owner, areaB)
        assert(runB.t == ticks + 1)

        -- The older area's teardown still clears its own entry only.
        normal.onDestroy(owner, areaA, directorA)
        assert(runs[areaA.runId] == nil)
        assert(runs[areaB.runId] == runB)
        assert(bahamut.content.newest.garuda[1] == areaB.runId)
    end)
end)
