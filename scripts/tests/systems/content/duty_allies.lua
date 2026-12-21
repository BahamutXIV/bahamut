-----------------------------------
-- Spec: Duty Allies
-- bahamut.duty against plain fakes: ally and escort spawns, the opening
-- battle's pack pull and taunt, assist and retarget for allies that fight on
-- their own, escort follow and the ally death hook.
-----------------------------------

dofile('scripts/enum/modifier.lua')
dofile('scripts/enum/mob_modifier.lua')
dofile('scripts/utils/utils.lua')

local function loadInto(env, path)
    local chunk, err = assert(loadfile(path))
    setfenv(chunk, env)
    return chunk()
end

local function newWorld()
    local w = { spawns = {}, refuse = false }
    local env = setmetatable(
        {
            bahamut =
            {
                utils = bahamut.utils,
                modifier = bahamut.modifier,
                mobModifier = bahamut.mobModifier,
                actorState = { ACTIVE = 'active' },
            },
        }, { __index = _G })
    env.getWorldManager = function()
        return
        {
            spawnBattleNpcById = function(id, area, classId, displayName, level)
                w.spawns[#w.spawns + 1] = { id = id, area = area, classId = classId, displayName = displayName, level = level }
                if w.refuse then
                    return nil
                end

                return w.newActor(id, 0, 0)
            end,
        }
    end
    loadInto(env, 'scripts/globals/ally.lua')
    loadInto(env, 'scripts/globals/duty.lua')
    w.duty = env.bahamut.duty

    w.newActor = function(actorId, x, z, options)
        options = options or {}
        local actor =
        {
            actorId = actorId,
            actorClassId = options.classId or 1,
            positionX = x,
            positionY = 1,
            positionZ = z,
            hp = options.hp or 100,
            hpMax = 100,
            target = options.target,
            engagedNow = options.engaged == true,
            mods = {},
            mobMods = {},
            engages = {},
            enmity = {},
            moves = {},
        }
        function actor:isEngaged() return self.engagedNow end

        function actor:setMod(id, value) self.mods[id] = value end

        function actor:setMobMod(id, value) self.mobMods[id] = value end

        function actor:engage(other)
            self.engages[#self.engages + 1] = other.actorId
            self.engagedNow = true
        end

        function actor:addBaseEnmity(other, amount)
            self.enmity[#self.enmity + 1] = { other.actorId, amount }
        end

        function actor:moveTo(x2, y2, z2) self.moves[#self.moves + 1] = { x2, y2, z2 } end

        return actor
    end

    return w
end

describe('duty spawns', function()
    it('spawns an ally at the asked level and gives it the rule mods', function()
        local w = newWorld()
        local duty = w.duty.new()
        local ally = duty:spawnAlly(184001, 'area', { level = 11, damagePercent = -50, hpFloor = 1 })
        assert(ally ~= nil)
        local spawn = w.spawns[1]
        assert(spawn.id == 184001 and spawn.area == 'area' and spawn.level == 11 and spawn.classId == nil)
        assert(ally.mods[bahamut.modifier.AUTO_ATTACK_DAMAGE] == -50, 'the damage percent lands on the ally')
        assert(ally.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 1, 'the HP floor lands on the ally')
    end)

    it('leaves the mods alone when the options name none', function()
        local w = newWorld()
        local ally = w.duty.new():spawnAlly(184001, 'area')
        assert(next(ally.mods) == nil and w.spawns[1].level == nil)
    end)

    it('answers nil for a refused spawn and tracks nothing', function()
        local w = newWorld()
        w.refuse = true
        local duty = w.duty.new()
        assert(duty:spawnAlly(1, 'area') == nil and duty:spawnEnemy(2, 'area', { level = 3 }) == nil)
        assert(#duty.order == 0)
        assert(w.spawns[2].level == 3, 'a foe spawn carries its level')
    end)

    it('holds an escort passive and walks it behind its leader at the gap', function()
        local w = newWorld()
        local duty = w.duty.new()
        local leader = w.newActor(900, 30, 0)
        local escort = duty:spawnEscort(184003, 'area', leader, 4)
        assert(escort.mobMods[bahamut.mobModifier.NO_AUTO_ATTACK] == 1, 'the escort never swings')
        assert(escort.mobMods[bahamut.mobModifier.NO_CAST] == 1, 'the escort never casts')
        duty:update(0, {}, {}, { escort, leader })
        assert(#escort.moves == 1, 'an escort 30 yalms back steps toward the leader')
        assert(escort.moves[1][1] == 6, 'the step is the escort step')

        escort.positionX = 28
        duty:update(0, {}, {}, { escort, leader })
        assert(#escort.moves == 1, 'an escort inside the gap stays put')
    end)

    it('chains an escort behind another escort', function()
        local w = newWorld()
        local duty = w.duty.new()
        local leader = w.newActor(900, 100, 0)
        local first = duty:spawnEscort(1, 'area', leader, 5)
        local second = duty:spawnEscort(2, 'area', first, 6)
        first.positionX, second.positionX = 50, 20
        duty:update(0, {}, {}, { first, second, leader })
        assert(#first.moves == 1 and #second.moves == 1, 'both escorts close on their own leaders')
        assert(second.moves[1][1] == 26, 'the second walks toward the first at x=50, not the leader')
    end)

    it('floors an escort gap at one yalm', function()
        local w = newWorld()
        local duty = w.duty.new()
        local leader = w.newActor(900, 10, 0)
        local escort = duty:spawnEscort(1, 'area', leader, 0)
        assert(duty:entryOf(escort).gap == 1)
    end)
end)

describe('duty ally death', function()
    it('calls the hook once for a registered ally that leaves the roster', function()
        local w = newWorld()
        local fallen = {}
        local duty = w.duty.new({ onAllyDeath = function(_, entry) fallen[#fallen + 1] = entry.actorId end })
        local a = duty:spawnAlly(1, 'area')
        local b = duty:spawnAlly(2, 'area')
        duty:update(0, {}, {}, { a, b })
        assert(#fallen == 0, 'a standing ally is not dead')
        duty:update(0, {}, {}, { b })
        duty:update(0, {}, {}, { b })
        assert(#fallen == 1 and fallen[1] == a.actorId, 'the departed ally is reported once')
    end)

    it('does not report an ally that never reached the roster', function()
        local w = newWorld()
        local fallen = 0
        local duty = w.duty.new({ onAllyDeath = function() fallen = fallen + 1 end })
        duty:spawnAlly(1, 'area')
        duty:update(0, {}, {}, {})
        assert(fallen == 0, 'a spawn still loading is no death')
    end)
end)

describe('duty assist', function()
    local function setup(aggressive)
        local w = newWorld()
        local duty = w.duty.new()
        duty:setAllyAggressive(aggressive)
        local ally = duty:spawnAlly(1, 'area')
        return w, duty, ally
    end

    it('takes the nearest foe that already has hate', function()
        local w, duty, ally = setup(true)
        local near = w.newActor(10, 5, 0)
        local hurt = w.newActor(11, 30, 0)
        hurt.hp = 50
        duty:update(0, {}, { near, hurt }, { ally })
        assert(ally.engages[1] == 11, 'a hurt foe beats a nearer untouched one')
    end)

    it('picks the nearest foe within 40 yalms when aggressive and nothing has hate', function()
        local w, duty, ally = setup(true)
        local near, far = w.newActor(10, 20, 0), w.newActor(11, 39, 0)
        duty:update(0, {}, { far, near }, { ally })
        assert(ally.engages[1] == 10)
    end)

    it('leaves a foe past 40 yalms alone', function()
        local w, duty, ally = setup(true)
        duty:update(0, {}, { w.newActor(12, 41, 0) }, { ally })
        assert(#ally.engages == 0)
    end)

    it('waits for someone to be hit when not aggressive', function()
        local w, duty, ally = setup(false)
        local calm = w.newActor(10, 5, 0)
        duty:update(0, {}, { calm }, { ally })
        assert(#ally.engages == 0, 'a calm foe is left alone')
        calm.hp = 10
        duty:update(0, {}, { calm }, { ally })
        assert(ally.engages[1] == 10, 'a hurt foe is joined')
    end)

    it('leaves an escort and an engaged ally out of it', function()
        local w = newWorld()
        local duty = w.duty.new()
        local escort = duty:spawnEscort(1, 'area', w.newActor(900, 0, 0), 5)
        local busy = duty:spawnAlly(2, 'area')
        busy.engagedNow = true
        duty:update(0, {}, { w.newActor(10, 5, 0) }, { escort, busy })
        assert(#escort.engages == 0 and #busy.engages == 0)
    end)

    it('retargets an idle ally onto the nearest foe left when a foe falls', function()
        local w, duty, ally = setup(false)
        local a, b = w.newActor(10, 5, 0), w.newActor(11, 12, 0)
        a.hp, b.hp = 50, 100
        duty:update(0, {}, { a, b }, { ally })
        assert(ally.engages[#ally.engages] == 10)
        ally.engagedNow = false
        a.hp = 0
        duty:update(0, {}, { b }, { ally })
        assert(ally.engages[#ally.engages] == 11, 'the survivor is taken although nothing has hurt it')
    end)

    it('does not retarget when a foe leaves the roster alive', function()
        local w, duty, ally = setup(false)
        local a, b = w.newActor(10, 5, 0), w.newActor(11, 12, 0)
        a.hp, b.hp = 50, 100
        duty:update(0, {}, { a, b }, { ally })
        local engages = #ally.engages
        ally.engagedNow = false
        duty:update(0, {}, { b }, { ally })
        assert(#ally.engages == engages, 'a despawned foe is not a kill')
    end)
end)

describe('duty tank', function()
    it('pulls the pack onto a named tank once a foe is hit, outside the opening battle', function()
        local w = newWorld()
        local duty = w.duty.new()
        local tank = duty:spawnAlly(1, 'area')
        duty:setTank(tank, 3)
        local hit, calm = w.newActor(10, 5, 0), w.newActor(11, 8, 0)
        duty:update(0, {}, { hit, calm }, { tank })
        assert(#hit.enmity == 0 and #calm.enmity == 0, 'nothing is pulled while no foe is hit')
        hit.hp = 20
        duty:update(5, {}, { hit, calm }, { tank })
        assert(hit.enmity[1][2] == 5000 and calm.enmity[1][2] == 5000, 'the pack takes the tank at 5000')
        duty:update(7, {}, { hit, calm }, { tank })
        assert(#hit.enmity == 1, 'the taunt waits for the 3 s pull')
        duty:update(8, {}, { hit, calm }, { tank })
        assert(hit.enmity[2][2] == 20000 and #calm.enmity == 1, 'the hit foe alone takes the taunt')
    end)
end)

describe('duty opening battle', function()
    local function setup()
        local w = newWorld()
        local duty = w.duty.new({ opening = true, tankClassId = 7 })
        local tank = w.newActor(1, 0, 0, { classId = 7 })
        local caster = w.newActor(2, 0, 3, { classId = 8 })
        local player = w.newActor(900, 2, 0, { engaged = true, target = 10 })
        local hit = w.newActor(10, 6, 0, { hp = 40 })
        local fresh = w.newActor(11, 7, 0)
        return w, duty, tank, caster, player, hit, fresh
    end

    it('gives adopted allies half damage and a 1 HP floor, once', function()
        local _, duty, tank, caster, player, hit = setup()
        duty:update(0, { player }, { hit }, { tank, caster })
        duty:update(1, { player }, { hit }, { tank, caster })
        assert(tank.mods[bahamut.modifier.AUTO_ATTACK_DAMAGE] == -50 and caster.mods[bahamut.modifier.AUTO_ATTACK_DAMAGE] == -50)
        assert(tank.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 1 and caster.mods[bahamut.modifier.MINIMUM_HP_LOCK] == 1)
    end)

    it('holds the allies until a foe is hit, then sends the pack to the tank at 5000', function()
        local w, duty, tank, caster, player, hit, fresh = setup()
        hit.hp = 100
        duty:update(0, { player }, { hit, fresh }, { tank, caster })
        assert(tank.mobMods[bahamut.mobModifier.NO_AUTO_ATTACK] == 1, 'allies hold before the first blow')
        assert(caster.mobMods[bahamut.mobModifier.STANDBACK_RANGE] == 6)
        assert(#hit.enmity == 0, 'no foe is pulled before a blow lands')

        hit.hp = 40
        duty:update(1, { player }, { hit, fresh }, { tank, caster })
        assert(tank.mobMods[bahamut.mobModifier.NO_AUTO_ATTACK] == 0, 'the hold lifts at the first blow')
        assert(hit.engages[1] == 1 and hit.enmity[1][1] == 1 and hit.enmity[1][2] == 5000, 'the hit foe turns on the tank')
        assert(fresh.engages[1] == 1 and fresh.enmity[1][2] == 5000, 'the rest of the pack follows')
    end)

    it('lifts the hold when a caster hurts a foe without auto-attacking', function()
        local _, duty, tank, caster, player, hit, fresh = setup()
        player.isEngaged = function() return false end
        hit.hp = 100
        duty:update(0, { player }, { hit, fresh }, { tank, caster })
        assert(tank.mobMods[bahamut.mobModifier.NO_AUTO_ATTACK] == 1, 'allies hold before the first blow')
        hit.hp = 40
        duty:update(1, { player }, { hit, fresh }, { tank, caster })
        assert(tank.mobMods[bahamut.mobModifier.NO_AUTO_ATTACK] == 0, 'the spell lifts the hold')
        assert(caster.mobMods[bahamut.mobModifier.NO_CAST] == 0)
        assert(hit.enmity[1][2] == 5000, 'the hit foe turns on the tank')
    end)

    it('lands the taunt after the pull delay, once, on the pulled foe only', function()
        local _, duty, tank, caster, player, hit, fresh = setup()
        duty:update(10, { player }, { hit, fresh }, { tank, caster })
        duty:update(11, { player }, { hit, fresh }, { tank, caster })
        assert(#hit.enmity == 1, 'inside the delay only the pack enmity stands')
        duty:update(11.5, { player }, { hit, fresh }, { tank, caster })
        duty:update(12, { player }, { hit, fresh }, { tank, caster })
        assert(#hit.enmity == 2 and hit.enmity[2][2] == 20000, 'the pulled foe takes the taunt at 1.5 s')
        assert(#fresh.enmity == 1, 'the rest of the pack is not taunted')
        assert(tank.enmity[1][1] == 10 and tank.enmity[1][2] == 5000, 'the tank holds the pulled foe')
        assert(tank.engages[#tank.engages] == 10, 'the tank turns on the pulled foe')
    end)

    it('honors a tank pull set by the script', function()
        local w, _, tank, caster, player, hit, fresh = setup()
        local duty = w.duty.new({ opening = true })
        duty:setTank(tank, 3)
        duty:update(0, { player }, { hit, fresh }, { tank, caster })
        duty:update(2, { player }, { hit, fresh }, { tank, caster })
        assert(#hit.enmity == 1, 'a 3 s pull has not landed at 2 s')
        duty:update(3, { player }, { hit, fresh }, { tank, caster })
        assert(hit.enmity[#hit.enmity][2] == 20000, 'it lands at 3 s')
    end)

    it('turns idle allies onto the nearest foe once the player target falls', function()
        local _, duty, tank, caster, player, hit, fresh = setup()
        duty:update(0, { player }, { hit, fresh }, { tank, caster })
        caster.engagedNow = false
        player.target = nil
        hit.hp = 0
        duty:update(1, { player }, { fresh }, { tank, caster })
        assert(caster.engages[#caster.engages] == 11, 'the caster takes the foe left')
    end)
end)
