-- Runs under trust_rules_tests.cpp with TRUST_DIR set to modules/trust/.

local directory = TRUST_DIR
local rules = assert(loadfile(directory .. 'trust_rules.lua'))()
local gearData = assert(loadfile(directory .. 'trust_gear_data.lua'))()
local gear = assert(loadfile(directory .. 'trust_gear.lua'))()(rules, gearData)

local failures = 0

local function case(name, fn)
    local ok, err = pcall(fn)
    if ok then
        print('ok   ' .. name)
    else
        failures = failures + 1
        print('FAIL ' .. name .. ': ' .. tostring(err))
    end
end

local function eq(actual, expected, what)
    if actual ~= expected then
        error(string.format('%s: expected %s, got %s', what or 'value', tostring(expected), tostring(actual)), 2)
    end
end

local function contains(list, value)
    for _, entry in ipairs(list) do
        if entry == value then
            return true
        end
    end

    return false
end

-----------------------------------
-- Rules
-----------------------------------

case('limit by class level', function()
    local expected = { [1] = 0, [4] = 0, [5] = 1, [19] = 1, [20] = 2, [24] = 2, [25] = 3, [29] = 3, [30] = 4, [49] = 4, [50] = 7 }
    for level, count in pairs(expected) do
        eq(rules.limitForLevel(level), count, 'limit at level ' .. level)
    end
end)

case('limit refusal and bench texts', function()
    eq(rules.limitMessage(4, 0), 'You must be level 5 to hire a companion.')
    eq(rules.limitMessage(5, 1), 'At level 5 you can bring 1 companion. Reach level 20 to bring more.')
    eq(rules.limitMessage(30, 4), 'At level 30 you can bring 4 companions. Reach level 50 to bring more.')
    eq(rules.limitMessage(50, 7), 'You already have 7 companions, the most you can bring.')
    eq(rules.benchMessage('Liesl Brannagh', 4), 'Liesl Brannagh leaves your party: companions need you at level 5.')
    eq(rules.benchMessage('Liesl Brannagh', 22), 'Liesl Brannagh leaves your party: at level 22 you can bring 2 companions.')
end)

case('trust level clamps to 1..50', function()
    eq(rules.trustLevel(0), 1)
    eq(rules.trustLevel(23), 23)
    eq(rules.trustLevel(80), 50)
    eq(rules.trustLevel(nil), 1)
end)

case('persona lookup by first name, full name and display name', function()
    eq(rules.findPersona('aldric').id, 1)
    eq(rules.findPersona('ALDRIC IRONHAND').id, 1)
    eq(rules.findPersona('Brakka').id, 2)
    eq(rules.findPersona("R'zhanna").id, 4)
    eq(rules.findPersona('rzhanna qoht').id, 4)
    eq(rules.findPersona('liesl').id, 7)
    eq(rules.findPersona('nobody'), nil)
    eq(rules.findPersona(''), nil)
    eq(rules.personaByName("R'zhanna Qoht").id, 4)
    eq(rules.personaByName('r zhanna qoht'), nil)
    eq(rules.personaByName(''), nil)
end)

case('every placement maps to its persona', function()
    for _, persona in ipairs(rules.personas) do
        for city in pairs(rules.cities) do
            eq(rules.recruiterPersona('trust_' .. persona.key .. '_' .. city), persona.id, persona.key .. ' ' .. city)
        end
    end

    eq(rules.recruiterPersona('Estrilda'), nil)
    eq(rules.recruiterPersona('trust_aldric_nowhere'), nil)
    eq(rules.recruiterPersona('trust_nobody_limsa'), nil)
    eq(rules.recruiterPersona(nil), nil)
end)

case('class parsing by abbreviation, name and id', function()
    eq(rules.parseClass('GLA'), 3)
    eq(rules.parseClass('cnj'), 23)
    eq(rules.parseClass('Thaumaturge'), 22)
    eq(rules.parseClass('8'), 8)
    eq(rules.parseClass('pgl'), 2)
    eq(rules.parseClass('MRD'), 4)
    eq(rules.parseClass('marauder'), 4)
    eq(rules.parseClass('PLD'), 16)
    eq(rules.parseClass('white mage'), 27)
    eq(rules.parseClass('26'), 26)
    eq(rules.parseClass('crp'), nil)
    eq(rules.parseClass('5'), nil)
    eq(rules.parseClass(''), nil)
end)

case('persona and class split from one argument', function()
    local text, classId = rules.splitPersonaAndClass('Aldric Ironhand ARC')
    eq(text, 'Aldric Ironhand')
    eq(classId, 7)
    text, classId = rules.splitPersonaAndClass('brakka')
    eq(text, 'brakka')
    eq(classId, nil)
    text, classId = rules.splitPersonaAndClass('gaspard 3')
    eq(text, 'gaspard')
    eq(classId, 3)
    text, classId = rules.splitPersonaAndClass('liesl whm')
    eq(text, 'liesl')
    eq(classId, 27)
    text, classId = rules.splitPersonaAndClass('ysolde white mage')
    eq(text, 'ysolde')
    eq(classId, 27)
    text, classId = rules.splitPersonaAndClass('Aldric Ironhand Black Mage')
    eq(text, 'Aldric Ironhand')
    eq(classId, 26)
    text, classId = rules.splitPersonaAndClass('white mage')
    eq(text, 'white mage')
    eq(classId, nil)
end)

case('every persona default class is a class', function()
    for _, persona in ipairs(rules.personas) do
        eq(rules.classes[persona.defaultClass] ~= nil, true, persona.name)
    end
end)

case('a job needs level 30 and fights as its class below it', function()
    local classId, jobId = rules.resolveClass(16, 29)
    eq(classId, 3)
    eq(jobId, 0)
    classId, jobId = rules.resolveClass(16, 30)
    eq(classId, 3)
    eq(jobId, 16)
    for job, entry in pairs(rules.jobs) do
        eq(select(1, rules.resolveClass(job, 50)), entry.classId, 'job ' .. job)
    end

    classId, jobId = rules.resolveClass(23, 50)
    eq(classId, 23)
    eq(jobId, 0)
    eq(rules.resolveClass(5, 50), nil)
end)

case('the recruiter cycle visits every class once', function()
    local seen = {}
    local id = 3
    for _ = 1, #rules.classOrder do
        id = rules.nextClass(id)
        eq(seen[id], nil, 'repeat ' .. id)
        seen[id] = true
    end

    eq(id, 3)
    eq(rules.nextClass(22), 3)
    eq(rules.nextClass(16), 2, 'a job cycles from its class')
end)

case('hire encoding round trips for classes and jobs', function()
    for _, persona in ipairs(rules.personas) do
        for id in pairs(rules.classes) do
            local p, c = rules.decodeHire(rules.encodeHire(persona.id, id))
            eq(p, persona.id)
            eq(c, id)
        end

        for id in pairs(rules.jobs) do
            local p, c = rules.decodeHire(rules.encodeHire(persona.id, id))
            eq(p, persona.id)
            eq(c, id)
        end
    end
end)

case('decoding rejects empty, unknown and unsupported values', function()
    eq(rules.decodeHire(0), nil)
    eq(rules.decodeHire(-5), nil)
    eq(rules.decodeHire(nil), nil)
    eq(rules.decodeHire(900 + 3), nil)
    eq(rules.decodeHire(100 + 5), nil)
    eq(rules.decodeHire(103), 1)
end)

case('stored hires keep slot order and skip bad slots', function()
    local vars = { Trust_Hire1 = 303, Trust_Hire2 = 0, Trust_Hire3 = 702, Trust_Hire4 = 303, Trust_Hire5 = 999 }
    local hires = rules.readHires(function(name) return vars[name] or 0 end)
    eq(#hires, 2, 'hire count')
    eq(hires[1].personaId, 3)
    eq(hires[1].classId, 3)
    eq(hires[2].personaId, 7)
    eq(hires[2].classId, 2)
end)

case('writing hires clears unused slots', function()
    local vars = { Trust_Hire1 = 103, Trust_Hire2 = 207, Trust_Hire3 = 303 }
    rules.writeHires({ { personaId = 5, classId = 22 } }, function(name, value) vars[name] = value end)
    eq(vars.Trust_Hire1, 522)
    eq(vars.Trust_Hire2, 0)
    eq(vars.Trust_Hire3, 0)
    eq(vars.Trust_Hire7, 0)
end)

case('talk lines substitute the class or job name', function()
    eq(rules.line(rules.getPersona(1), 'change', 3), "A gladiator, then. I'll manage.")
    eq(rules.line(rules.getPersona(7), 'same', 2), 'Already a pugilist, love.')
    eq(rules.line(rules.getPersona(2), 'greetHired', 16), "What, the paladin's work not good enough for you?")
end)

-----------------------------------
-- Gear
-----------------------------------

case('gear rows are well formed and unique per key', function()
    local keys = {}
    for _, row in ipairs(gearData) do
        eq(#row, 5, 'row width')
        local key = table.concat({ row[1], row[2], row[3], row[4] }, ':')
        eq(keys[key], nil, 'duplicate key ' .. key)
        keys[key] = true
    end

    eq(#gearData, 1009)
end)

case('a level 1 gladiator wears the creation kit and underwear', function()
    local bySlot = gear.selectBySlot(1, 3, 0, 1)
    eq(bySlot[0], 4030010, 'weapon')
    eq(bySlot[9], 8040001, 'undershirt')
    eq(bySlot[11], 8060001, 'undergarment')
    eq(bySlot[1], nil, 'no shield yet')
end)

case('a level 8 kit matches the recruiter look', function()
    local bySlot = gear.selectBySlot(1, 3, 0, 8)
    eq(bySlot[0], 4030110, 'weapon')
    eq(bySlot[1], 4100709, 'shield')
    eq(bySlot[8], 8011515, 'head')
    eq(bySlot[10], 8030819, 'body')
    eq(bySlot[12], 8050609, 'legs')
end)

case('the later seed wins a duplicate shield row', function()
    eq(gear.selectBySlot(1, 3, 0, 5)[1], 4100604)
end)

case('persona underwear follows the persona tribe', function()
    eq(gear.selectBySlot(2, 4, 0, 1)[9], 8040014)
    eq(gear.selectBySlot(3, 23, 0, 1)[9], 8040006)
    eq(gear.selectBySlot(7, 2, 0, 1)[11], 8060002)
end)

case('a job wears job gear only from its level 50 set', function()
    local job = gear.loadout(1, 16, 50)
    eq(job.classId, 3)
    eq(job.jobId, 16)
    eq(job.level, 50)
    eq(job.gear[1], 4030507, 'Ifrit blade')
    eq(contains(job.gear, 4100206), true, 'job shield')

    local below = gear.loadout(1, 16, 49)
    eq(below.jobId, 16)
    eq(contains(below.gear, 4030507), false, 'job weapon below its level')
end)

case('a job below level 30 falls back to its class', function()
    local loadout = gear.loadout(1, 16, 29)
    eq(loadout.classId, 3)
    eq(loadout.jobId, 0)
    eq(loadout.gear[1], gear.select(1, 3, 0, 29)[1])
    eq(contains(loadout.gear, 4030507), false)
end)

case('archers and bards carry arrows', function()
    eq(gear.loadout(4, 7, 10).gear[#gear.loadout(4, 7, 10).gear], 3920004)
    eq(contains(gear.loadout(4, 18, 50).gear, 3920004), true)
    eq(contains(gear.loadout(4, 18, 50).gear, 4070309), true, 'bard weapon')
    eq(contains(gear.loadout(1, 3, 50).gear, 3920004), false)
    eq(contains(gear.loadout(2, 4, 50).gear, 3920004), false)
end)

case('loadout level is clamped and bad ids are refused', function()
    eq(gear.loadout(1, 3, 0).level, 1)
    eq(gear.loadout(1, 3, 99).level, 50)
    eq(gear.loadout(1, 5, 10), nil)
end)

case('every persona and class has a body at every tier', function()
    for _, persona in ipairs(rules.personas) do
        for id in pairs(rules.classes) do
            for _, level in ipairs({ 1, 5, 20, 50 }) do
                local loadout = gear.loadout(persona.id, id, level)
                eq(#loadout.gear >= 2, true, persona.key .. ' ' .. id .. ' ' .. level)
                eq(#loadout.gear <= 24, true, 'gear count')
            end
        end
    end
end)

-----------------------------------
-- Service with a fake player
-----------------------------------

-- A fake leader that records trust calls the way the engine does: a spawn
-- or despawn takes effect when flush runs, and reads inside one dispatch see
-- the pending despawns but not the pending spawns.
local function newWorld()
    local sent = {}
    bahamut =
    {
        messageType = { SAY = 1, SYSTEM = 32, SYSTEM_ERROR = 33 },
        eventActor = { idOf = function(value) return type(value) == 'table' and value.actorId or value end },
    }

    local config = { useClientAsk = false }
    local service = assert(loadfile(directory .. 'trust_service.lua'))()(rules, gear, config)

    local player =
    {
        vars = {},
        level = 30,
        roster = nil,
        leader = true,
        trusts = {},
        pendingSpawns = {},
        pendingDespawns = {},
        spawned = {},
        loadouts = {},
        orders = {},
        nextId = 90000000,
        refuseSpawn = false,
        ended = 0,
        isTrustMember = false,
        gmLevel = 0,
    }

    function player:getID() return 77 end
    function player:getLevel() return self.level end
    function player:getGmLevel() return self.gmLevel end
    function player:getCharVar(name) return self.vars[name] or 0 end
    function player:setCharVar(name, value) self.vars[name] = value end
    function player:getPartyRoster() return self.roster end
    function player:isPartyLeader() return self.leader end
    function player:isTrust() return self.isTrustMember end
    function player:endEvent() self.ended = self.ended + 1 end
    function player:sendMessage(kind, sender, text) sent[#sent + 1] = { kind = kind, sender = sender, text = text } end

    local function pending(id)
        return player.pendingDespawns[id] == true
    end

    local function count()
        local total = #player.pendingSpawns
        for _, trust in ipairs(player.trusts) do
            if not pending(trust.id) then
                total = total + 1
            end
        end

        return total
    end

    function player:getTrusts()
        local ids = {}
        for _, trust in ipairs(self.trusts) do
            if not pending(trust.id) then
                ids[#ids + 1] = trust.id
            end
        end

        return ids
    end

    function player:getActorInInstance(id)
        for _, trust in ipairs(self.trusts) do
            if trust.id == id then
                return { getName = function() return trust.name end }
            end
        end

        return nil
    end

    function player:spawnTrust(spec)
        if self.refuseSpawn or count() >= 7 then
            return false
        end

        self.pendingSpawns[#self.pendingSpawns + 1] = spec
        self.spawned[#self.spawned + 1] = spec
        return true
    end

    function player:despawnTrust(id)
        for _, trust in ipairs(self.trusts) do
            if trust.id == id and not pending(id) then
                self.pendingDespawns[id] = true
                return true
            end
        end

        return false
    end

    function player:clearTrusts()
        local cleared = 0
        for _, trust in ipairs(self.trusts) do
            if not pending(trust.id) then
                self.pendingDespawns[trust.id] = true
                cleared = cleared + 1
            end
        end

        return cleared
    end

    function player:setTrustLoadout(id, loadout)
        for _, trust in ipairs(self.trusts) do
            if trust.id == id and not pending(id) then
                self.loadouts[#self.loadouts + 1] = { id = id, loadout = loadout }
                return true
            end
        end

        return false
    end

    function player:orderTrust(id, spec)
        for _, trust in ipairs(self.trusts) do
            if trust.id == id and not pending(id) then
                self.orders[#self.orders + 1] = { id = id, spec = spec }
                return true
            end
        end

        return false
    end

    function player:getCursorTarget()
        return self.cursor
    end

    -- Ends the dispatch: pending spawns become trusts, pending despawns leave.
    function player:flush()
        local kept = {}
        for _, trust in ipairs(self.trusts) do
            if not pending(trust.id) then
                kept[#kept + 1] = trust
            end
        end

        for _, spec in ipairs(self.pendingSpawns) do
            self.nextId = self.nextId + 1
            kept[#kept + 1] = { id = self.nextId, name = spec.name }
        end

        self.trusts = kept
        self.pendingSpawns = {}
        self.pendingDespawns = {}
    end

    return service, player, sent
end

local function lastText(sent)
    return sent[#sent] and sent[#sent].text or nil
end

local function textsOf(sent)
    local texts = {}
    for _, line in ipairs(sent) do
        texts[#texts + 1] = line.text
    end

    return texts
end

case('hire spawns the persona with its loadout and stores the hire', function()
    local service, player, sent = newWorld()
    player.level = 23
    eq(service.run(player, 'hire ysolde'), nil)
    eq(#player.spawned, 1)
    local spec = player.spawned[1]
    eq(spec.account, 'trust_personas')
    eq(spec.name, 'Ysolde Thornmere')
    eq(spec.classId, 23)
    eq(spec.jobId, 0)
    eq(spec.level, 23)
    eq(type(spec.gear), 'table')
    eq(player.vars.Trust_Hire1, 323)
    eq(sent[1].kind, 1, 'persona line is a say message')
    eq(sent[1].sender, 'Ysolde Thornmere')
    eq(lastText(sent), 'Ysolde Thornmere joins your party as a conjurer.')
end)

case('hire below level 5 is refused', function()
    local service, player, sent = newWorld()
    player.level = 4
    service.run(player, 'hire aldric')
    eq(#player.spawned, 0)
    eq(lastText(sent), 'You must be level 5 to hire a companion.')
    eq(sent[#sent].kind, 33)
end)

case('hire past the level limit is refused', function()
    local service, player, sent = newWorld()
    player.level = 5
    service.run(player, 'hire aldric')
    service.run(player, 'hire brakka')
    eq(#player.spawned, 1)
    eq(lastText(sent), 'At level 5 you can bring 1 companion. Reach level 20 to bring more.')
end)

case('a persona cannot be hired twice', function()
    local service, player, sent = newWorld()
    service.run(player, 'hire aldric')
    service.run(player, 'hire Aldric Ironhand')
    eq(#player.spawned, 1)
    eq(lastText(sent), 'Aldric Ironhand is already with you.')
end)

case('a companion cannot hire', function()
    local service, player = newWorld()
    player.isTrustMember = true
    eq(service.hire(player, 1, 3), "A companion can't hire a companion.")
end)

case('an unknown persona or class is refused', function()
    local service, player = newWorld()
    eq(service.hire(player, 99, 3), "That adventurer isn't available.")
    eq(service.hire(player, 1, 9), "That adventurer can't take up that class.")
end)

case('a guest in another party cannot hire', function()
    local service, player = newWorld()
    player.roster = { members = { { actorId = 88 }, { actorId = 77 } } }
    player.leader = false
    eq(service.hire(player, 1, 3), 'Only the party leader can hire companions.')
    eq(#player.spawned, 0)
    eq(player.vars.Trust_Hire1, nil)
end)

case('a leader with other players can hire up to a full party', function()
    local service, player = newWorld()
    player.level = 50
    local members = { { actorId = 77 } }
    for index = 1, 6 do
        members[#members + 1] = { actorId = 100 + index }
    end

    player.roster = { members = members }
    eq(service.hire(player, 1, 3), nil, 'seventh member fits')
    player.flush(player)
    members[#members + 1] = { actorId = 90000001 }
    eq(service.hire(player, 2, 4), 'Your party is full (8 members). Dismiss a companion first.')
end)

case('seven companions fill the party and the eighth is refused', function()
    local service, player = newWorld()
    player.level = 50
    for personaId = 1, 7 do
        eq(service.hire(player, personaId, 3), nil)
        player:flush()
    end

    eq(#player.trusts, 7)
    eq(player.vars.Trust_Hire7, 703)
end)

case('a refused spawn stores nothing', function()
    local service, player, sent = newWorld()
    player.refuseSpawn = true
    service.run(player, 'hire aldric')
    eq(player.vars.Trust_Hire1, nil)
    eq(lastText(sent), "Aldric Ironhand can't join you right now.")
end)

case('a job hire fights as its class below level 30', function()
    local service, player = newWorld()
    player.level = 29
    eq(service.hire(player, 1, 16), nil)
    eq(player.spawned[1].classId, 3)
    eq(player.spawned[1].jobId, 0)
    eq(player.vars.Trust_Hire1, 116)

    local atThirty, thirty = newWorld()
    thirty.level = 30
    eq(atThirty.hire(thirty, 1, 16), nil)
    eq(thirty.spawned[1].classId, 3)
    eq(thirty.spawned[1].jobId, 16)
end)

case('class change refits a present trust and stores the class', function()
    local service, player, sent = newWorld()
    service.run(player, 'hire liesl')
    player:flush()
    service.run(player, 'class liesl ARC')
    eq(#player.loadouts, 1)
    eq(player.loadouts[1].id, player.trusts[1].id)
    eq(player.loadouts[1].loadout.classId, 7)
    eq(player.vars.Trust_Hire1, 707)
    eq(lastText(sent), rules.line(rules.getPersona(7), 'change', 7))
end)

case('class change for a benched hire only stores the class', function()
    local service, player = newWorld()
    player.vars.Trust_Hire1 = 702
    eq(service.changeClass(player, 7, 3), nil)
    eq(#player.loadouts, 0)
    eq(player.vars.Trust_Hire1, 703)
    eq(service.changeClass(player, 1, 3), "Aldric Ironhand isn't with you.")
end)

case('dismiss removes the trust and the stored hire', function()
    local service, player = newWorld()
    service.run(player, 'hire aldric')
    service.run(player, 'hire brakka')
    player:flush()
    service.run(player, 'dismiss aldric')
    eq(player.pendingDespawns[player.trusts[1].id], true)
    eq(player.vars.Trust_Hire1, 204)
    eq(player.vars.Trust_Hire2, 0)
    player:flush()
    eq(#player.trusts, 1)
    service.run(player, 'dismiss all')
    player:flush()
    eq(#player.trusts, 0)
    eq(player.vars.Trust_Hire1, 0)
end)

case('oust dismisses a trust by id or name and forgets it', function()
    local service, player, sent = newWorld()
    service.run(player, 'hire aldric')
    service.run(player, 'hire brakka')
    player:flush()
    local first, second = player.trusts[1].id, player.trusts[2].id
    eq(service.kick(player, first), true)
    eq(lastText(sent), 'Aldric Ironhand leaves your party.')
    eq(player.vars.Trust_Hire1, 204)
    eq(service.kick(player, 'Brakka Stonejaw'), true)
    eq(player.pendingDespawns[second], true)
    eq(service.kick(player, 'Somebody Else'), false)
    eq(service.kick(player, 12345), false)
    eq(service.kick(player, nil), false)
end)

case('breaking up forgets every hire and leaving keeps them', function()
    local service, player = newWorld()
    service.run(player, 'hire aldric')
    service.run(player, 'hire brakka')
    player:flush()
    eq(service.releaseAll(player), 2)
    eq(player.vars.Trust_Hire1, 103)
    eq(player.vars.Trust_Hire2, 204)
    player:flush()
    eq(service.dismissAll(player), 0)
    eq(player.vars.Trust_Hire1, 0)
    eq(player.vars.Trust_Hire2, 0)
end)

case('restore summons the missing hires once the first spawn is visible', function()
    local service, player = newWorld()
    player.vars.Trust_Hire1 = 103
    player.vars.Trust_Hire2 = 707
    service.restore(player)
    eq(#player.spawned, 2)
    player:flush()
    service.restore(player)
    eq(#player.spawned, 2, 'a second restore must not duplicate')
end)

case('restore keeps the hires past the limit stored and does not spawn them', function()
    local service, player = newWorld()
    player.level = 20
    player.vars.Trust_Hire1 = 103
    player.vars.Trust_Hire2 = 203
    player.vars.Trust_Hire3 = 323
    service.restore(player)
    eq(#player.spawned, 2)
    eq(player.vars.Trust_Hire3, 323)
end)

case('restore does nothing for a guest in another party', function()
    local service, player = newWorld()
    player.vars.Trust_Hire1 = 103
    player.roster = { members = { { actorId = 88 }, { actorId = 77 } } }
    player.leader = false
    service.restore(player)
    eq(#player.spawned, 0)
    eq(player.vars.Trust_Hire1, 103)
end)

case('a level drop benches the newest hires and a rise brings them back', function()
    local service, player, sent = newWorld()
    player.level = 25
    service.run(player, 'hire aldric')
    service.run(player, 'hire brakka')
    service.run(player, 'hire ysolde')
    player:flush()
    eq(#player.trusts, 3)

    player.level = 20
    service.sync(player)
    eq(#player.loadouts, 2, 'the two that stay are refitted')
    eq(player.loadouts[1].loadout.level, 20)
    eq(player.pendingDespawns[player.trusts[3].id], true)
    eq(lastText(sent), 'Ysolde Thornmere leaves your party: at level 20 you can bring 2 companions.')
    eq(player.vars.Trust_Hire3, 323, 'the hire stays stored')
    player:flush()

    player.level = 25
    service.sync(player)
    eq(#player.spawned, 4, 'the benched hire is summoned again')
    eq(player.spawned[4].name, 'Ysolde Thornmere')
    eq(player.spawned[4].level, 25)

    player:flush()
    player.level = 4
    service.sync(player)
    eq(lastText(sent), 'Ysolde Thornmere leaves your party: companions need you at level 5.')
end)

case('a level change re-dresses trusts at the new level', function()
    local service, player = newWorld()
    player.level = 12
    service.run(player, 'hire aldric')
    player:flush()
    player.level = 40
    service.sync(player)
    eq(player.loadouts[1].loadout.level, 40)
    eq(contains(player.loadouts[1].loadout.gear, gear.selectBySlot(1, 3, 0, 40)[0]), true)
end)

case('talking to an unhired recruiter hires the default class', function()
    local service, player, sent = newWorld()
    service.talk(player, 6, 'talkDefault')
    eq(#player.spawned, 1)
    eq(player.spawned[1].classId, 8)
    eq(player.vars.Trust_Hire1, 608)
    eq(player.ended, 1)
    eq(sent[1].text, rules.getPersona(6).lines.greet)
end)

case('talking to a hired recruiter moves to the next class', function()
    local service, player, sent = newWorld()
    service.talk(player, 6, 'talkDefault')
    player:flush()
    service.talk(player, 6, 'talkDefault')
    eq(#player.loadouts, 1)
    eq(player.loadouts[1].loadout.classId, 7)
    eq(player.vars.Trust_Hire1, 607)
    eq(player.ended, 2)
    eq(contains(textsOf(sent), rules.line(rules.getPersona(6), 'change', 7)), true)
end)

case('a notice event or an unknown persona only ends the event', function()
    local service, player = newWorld()
    service.talk(player, 6, 'noticeEvent')
    service.talk(player, 99, 'talkDefault')
    eq(#player.spawned, 0)
    eq(player.ended, 2)
end)

case('the talk limit refusal is a system error', function()
    local service, player, sent = newWorld()
    player.level = 3
    service.talk(player, 1, 'talkDefault')
    eq(lastText(sent), 'You must be level 5 to hire a companion.')
    eq(sent[#sent].kind, 33)
    eq(player.ended, 1)
end)

case('the party set hires six jobs and skips Gaspard', function()
    local service, player, sent = newWorld()
    player.level = 50
    eq(service.run(player, 'party'), nil)
    eq(#player.spawned, 6)
    eq(player.spawned[1].jobId, 16)
    eq(player.spawned[2].jobId, 15)
    eq(player.vars.Trust_Hire1, 116)
    eq(player.vars.Trust_Hire6, 715)
    eq(lastText(sent), '6 companions hired at level 50.')

    player:flush()
    service.run(player, 'off')
    player:flush()
    eq(#player.trusts, 0)
    eq(player.vars.Trust_Hire1, 0)
    eq(lastText(sent), 'Companions dismissed.')
end)

case('the party set refuses while companions are here', function()
    local service, player, sent = newWorld()
    player.level = 50
    service.run(player, 'hire aldric')
    player:flush()
    local before = #player.spawned
    eq(service.run(player, 'party'), nil)
    eq(lastText(sent), 'Companions are already with you. Run "!trust off" first, then "!trust party".')
    eq(sent[#sent].kind, 33)
    eq(#player.spawned, before)
    eq(next(player.pendingDespawns), nil)
    eq(player.vars.Trust_Hire1, 103)
end)

case('the party set counts its own pending spawns toward the party size', function()
    local service, player, sent = newWorld()
    player.level = 50
    player.roster = { members = { { actorId = 77 }, { actorId = 101 }, { actorId = 102 }, { actorId = 103 } } }
    service.run(player, 'party')
    eq(#player.spawned, 4)
    eq(contains(textsOf(sent), 'Fufuzoro Nazoro: Your party is full (8 members). Dismiss a companion first.'), true)
    eq(lastText(sent), '4 companions hired at level 50.')
end)

case('the party set reports a refusal per persona', function()
    local service, player, sent = newWorld()
    player.level = 20
    service.run(player, 'party')
    eq(#player.spawned, 2)
    local texts = textsOf(sent)
    eq(contains(texts, 'Ysolde Thornmere: At level 20 you can bring 2 companions. Reach level 25 to bring more.'), true)
    eq(lastText(sent), '2 companions hired at level 20.')
end)

case('list shows hires and availability', function()
    local service, player, sent = newWorld()
    service.run(player, 'hire aldric')
    player:flush()
    player.vars.Trust_Hire2 = 702
    service.run(player, 'list')
    local texts = textsOf(sent)
    eq(contains(texts, 'Aldric Ironhand (Hyur Midlander male): hired as gladiator'), true)
    eq(contains(texts, 'Liesl Brannagh (Hyur Midlander female): hired as pugilist, not summoned'), true)
    eq(contains(texts, 'Brakka Stonejaw (Roegadyn Sea Wolf male): available, default marauder'), true)
end)

case('malformed input returns a usage sentence', function()
    local service, player = newWorld()
    eq(service.run(player, 'hire') ~= nil, true)
    eq(service.run(player, 'hire nobody') ~= nil, true)
    eq(service.run(player, 'class aldric') ~= nil, true)
    eq(service.run(player, 'dismiss') ~= nil, true)
    eq(service.run(player, 'fly') ~= nil, true)
    eq(service.run(player, ''), nil)
end)

case('order verbs reach the named trust, a full name included', function()
    local service, player, sent = newWorld()
    player.trusts = { { id = 11, name = 'Aldric Ironhand' }, { id = 12, name = 'Liesl Brannagh' } }

    eq(service.run(player, 'order aldric stay'), nil)
    eq(#player.orders, 1)
    eq(player.orders[1].id, 11)
    eq(player.orders[1].spec.kind, 'stay')

    eq(service.run(player, 'order Liesl Brannagh guard 9'), nil)
    eq(player.orders[2].id, 12)
    eq(player.orders[2].spec.kind, 'guard')
    eq(player.orders[2].spec.radius, 9)

    eq(service.run(player, 'order all heel'), nil)
    eq(#player.orders, 4)
    eq(lastText(sent), 'Liesl Brannagh comes to heel.')
end)

case('an attack order needs a cursor target and sends its actor id', function()
    local service, player, sent = newWorld()
    player.trusts = { { id = 11, name = 'Aldric Ironhand' } }

    eq(service.run(player, 'order aldric attack'), nil)
    eq(#player.orders, 0)
    eq(lastText(sent), 'Target a monster first.')

    player.cursor = { getID = function() return 4242 end, getName = function() return 'Wolf' end }
    eq(service.run(player, 'order aldric attack'), nil)
    eq(player.orders[1].spec.kind, 'attack')
    eq(player.orders[1].spec.target, 4242)
    eq(lastText(sent), 'Aldric Ironhand attacks Wolf.')
end)

case('order refusals and malformed input', function()
    local service, player, sent = newWorld()
    player.trusts = { { id = 11, name = 'Aldric Ironhand' } }

    eq(service.run(player, 'order') ~= nil, true)
    eq(service.run(player, 'order aldric') ~= nil, true)
    eq(service.run(player, 'order aldric dance') ~= nil, true)
    eq(service.run(player, 'order nobody stay') ~= nil, true)
    eq(service.run(player, 'order aldric guard 99') ~= nil, true)
    eq(#player.orders, 0)

    -- A hired persona that is not summoned takes no order.
    eq(service.run(player, 'order brakka stay'), nil)
    eq(#player.orders, 0)
    eq(lastText(sent), 'No companion is here to take that order.')
end)

case('spawn builds a trust from a saved character for a GM', function()
    local service, player, sent = newWorld()
    player.gmLevel = 3
    eq(service.run(player, 'spawn acct one | Some Name | 3 | 25'), nil)
    local spec = player.spawned[1]
    eq(spec.account, 'acct one')
    eq(spec.name, 'Some Name')
    eq(spec.classId, 3)
    eq(spec.level, 25)
    eq(spec.jobId, 0)
    eq(lastText(sent), 'Requested a trust of Some Name.')

    eq(service.run(player, 'spawn a|b|3|25|7'), nil)
    eq(player.spawned[2].jobId, 7)
end)

case('spawn, ids and clear need GM level 3', function()
    local service, player, sent = newWorld()
    player.gmLevel = 2
    eq(service.run(player, 'spawn a|b|3|25'), nil)
    eq(lastText(sent), 'spawn needs GM level 3.')
    eq(service.run(player, 'ids'), nil)
    eq(lastText(sent), 'ids needs GM level 3.')
    eq(service.run(player, 'clear'), nil)
    eq(lastText(sent), 'clear needs GM level 3.')
    eq(#player.spawned, 0)
end)

case('a refused spawn is reported', function()
    local service, player, sent = newWorld()
    player.gmLevel = 3
    player.refuseSpawn = true
    eq(service.run(player, 'spawn a|b|3|25'), nil)
    eq(sent[#sent].kind, 33)
end)

case('ids and clear report and dismiss the caller trusts', function()
    local service, player, sent = newWorld()
    player.gmLevel = 3
    player.trusts = { { id = 0x5F000001, name = 'X' }, { id = 0x5F000002, name = 'Y' } }
    eq(service.run(player, 'ids'), nil)
    eq(lastText(sent), '2 trusts: 0x5F000001, 0x5F000002.')
    eq(service.run(player, 'clear'), nil)
    eq(lastText(sent), 'Requested dismissing 2 trusts.')
    player:flush()
    eq(service.run(player, 'ids'), nil)
    eq(lastText(sent), '0 trusts.')
end)

case('spawn refuses bad input before spawning', function()
    local service, player = newWorld()
    player.gmLevel = 3
    local bad =
    {
        { 'spawn a|b|3',     'spawn needs an account, a name, a class and a level.' },
        { 'spawn |b|3|5',    'The account and name cannot be empty.' },
        { 'spawn a|b|0|5',   'The class must be 1 to 255 (got "0").' },
        { 'spawn a|b|3|51',  'The level must be 1 to 50 (got "51").' },
        { 'spawn a|b|3|5|x', 'The job must be 0 to 255 (got "x").' },
        { 'ids now',         '"ids" takes no arguments.' },
    }
    for _, row in ipairs(bad) do
        eq(service.run(player, row[1]), row[2], row[1])
    end

    eq(#player.spawned, 0)
end)

print(string.format('%d failure(s)', failures))
return failures
