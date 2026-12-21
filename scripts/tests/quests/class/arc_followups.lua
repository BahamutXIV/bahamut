-----------------------------------
-- Spec: Archer forest follow-ups and their private duties
-----------------------------------

if not (bahamut and bahamut.test and bahamut.test.walkthrough) then
    dofile('scripts/tests/helpers/walkthrough.lua')
end

if not (bahamut and bahamut.test and bahamut.test.msq and bahamut.test.msq.loadFixtureScript) then
    dofile('scripts/tests/helpers/msq_sandbox.lua')
end

if not (bahamut and bahamut.test and bahamut.test.content and bahamut.test.content.load) then
    dofile('scripts/tests/helpers/content_sandbox.lua')
end

dofile('scripts/enum/quest.lua')
dofile('scripts/enum/zone.lua')
dofile('scripts/enum/enpc_class.lua')
dofile('scripts/enum/quest_icon.lua')
dofile('scripts/enum/quest_graphic.lua')
dofile('scripts/enum/journal_marker.lua')
dofile('scripts/enum/item.lua')
dofile('scripts/enum/inventory_location.lua')
dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/inv_error.lua')
dofile('scripts/enum/actor_state.lua')
dofile('scripts/enum/display_name.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/globals/interaction/quest_items.lua')

local function chat(p, text)
    p.last = p.player:sendChat(text)
    return p:expectSucceeded()
end

local function moveTo(p, zone, x, y, z)
    assert(p.player:gotoZone(zone, x, y, z))
    p.player:completeZoneIn()
end

local function trigger(p, zone, uniqueId, push)
    local actor = p.app:scriptActorId(zone, uniqueId)
    assert(actor ~= 0, uniqueId .. ' must have a production spawn')
    return p:trigger(actor, push and 'pushDefault' or 'talkDefault', push and 'push' or 'talk'):expectSucceeded()
end

local function nonolato(p)
    moveTo(p, bahamut.zone.GRIDANIA_206, 232.880, 12.460, -1268.940)
    return trigger(p, bahamut.zone.GRIDANIA_206, 'Nonolato')
end

local function assertStep(p, id, prog, phase)
    p:assertHasQuest(id):assertPhase(id, phase)
    assert(p.player:getCharVar('Quest[' .. id .. ']Prog') == prog)
end

local function start(id, level, completed, skill)
    return bahamut.test.walkthrough.start(
        {
            zoneId = bahamut.zone.GRIDANIA_206,
            x = 232.880,
            y = 12.460,
            z = -1268.940,
            mainSkill = skill or 7,
            level = level,
            completed = completed,
            gmLevel = 3,
        })
end

local function accept(p, id)
    nonolato(p):expectDelegatedEvent('processEventNonolatoStart')
    p:advanceEvent(1):expectSucceeded():expectEnd()
    assertStep(p, id, 0, 0)
end

describe('The Foreboding Forest normal-entry walkthrough', function()
    local id = bahamut.quest.class.archer.THE_FOREBODING_FOREST
    local prerequisite = bahamut.quest.class.archer.FILLING_THE_QUIVER
    local keyItems = bahamut.inventoryLocation.KEYITEMS
    local path = 'scripts/quests/class/arc/02_The_Foreboding_Forest.lua'

    local function newWalk(level, completed, skill)
        return start(id, level or 30, completed or { prerequisite }, skill)
    end

    it('pins the retail quest reward and ambush owner', function()
        local quest = bahamut.test.msq.loadFixtureScript(path)
        assert(quest.settlement == 'native')
        assert(quest.rewards['completion:event'].exp == 3420 and quest.rewards['completion:event'].gil == 30000)
        assert(quest.rewards['completion:event'].items == nil and quest.rewards['completion:event'].seal_amount == nil)
        assert(quest.phases[0].markers[1] == 11016101 and quest.phases[7].markers[1] == 11016108)
        assert(quest.contentAreas.ambush.content == 'SimpleContentArc30001')
        assert(bahamut.instance.lookup.SimpleContentArc30001 == 'North_Shroud/The_Foreboding_Forest')
    end)

    it('refuses an archer below level 30', function()
        nonolato(newWalk(29)):expectNoDelegatedEvent('processEventNonolatoStart'):assertNoQuest(id)
    end)

    it('refuses a different active class', function()
        nonolato(newWalk(30, nil, 3)):expectNoDelegatedEvent('processEventNonolatoStart'):assertNoQuest(id)
    end)

    it('requires Filling the Quiver', function()
        nonolato(newWalk(30, {})):expectNoDelegatedEvent('processEventNonolatoStart'):assertNoQuest(id)
    end)

    it('declines and reopens the real offer without duplicating the letter', function()
        local p = newWalk()
        nonolato(p):expectDelegatedEvent('processEventNonolatoStart')
        p:advanceEvent(0):expectSucceeded():assertNoQuest(id)
        assert(p.player:itemCount(keyItems, 11000120) == 0)
        accept(p, id)
        nonolato(p):expectDelegatedEvent('processEvent007')
        p:advanceEvent():expectSucceeded()
        assert(p.player:itemCount(keyItems, 11000120) == 1)
    end)

    it('cleans the letter and receipts on abandon and accepts a fresh run', function()
        local p = newWalk()
        accept(p, id)
        chat(p, '!quest remove 110161'):assertNoQuest(id)
        assert(p.player:itemCount(keyItems, 11000120) == 0)
        accept(p, id)
        assert(p.player:itemCount(keyItems, 11000120) == 1)
    end)
end)

-- These hooks supplement the real entry walks with timeout/KO and stale-area paths.
for _, duty in ipairs(
    {
        { name = 'North Shroud ambush',   path = 'North_Shroud/The_Foreboding_Forest',          content = 'SimpleContentArc30001', id = 110161, from = 40, to = 45, phase = 6, x = -1602.120, z = -1854.220 },
        { name = 'Central Shroud escape', path = 'Central_Shroud/There_Can_Be_Only_One_Escape', content = 'SimpleContentArc30601', id = 110162, from = 10, to = 20, phase = 2, x = -383.130,  z = -542.290, escape = true },
        { name = 'Siward duel',           path = 'Central_Shroud/There_Can_Be_Only_One',        content = 'SimpleContentArc30602', id = 110162, from = 30, to = 40, phase = 4, x = -412.367,  z = -445.510 },
    }) do
    describe(duty.name .. ' lifecycle', function()
        local function load()
            local rec = { finishes = 0, ejects = 0, signals = 0, transitions = 0, engages = 0 }
            local mob = { actorId = 0x4F000001, hp = 100 }
            mob.changeState = function() end
            mob.getHP = function(self) return self.hp end
            local run = { valid = true }
            run.isValid = function(self) return self.valid end
            run.updateENpcs = function() end
            run.transition = function(_, spec)
                assert(spec.cause == 'immediate' and spec.prog.from == duty.from)
                assert(spec.prog.to == duty.to and spec.journal.phase == duty.phase)
                rec.transitions = rec.transitions + 1
                return 'applied'
            end
            local player = { actorId = 256, dead = false, privateArea = { name = duty.content }, pos = { [0] = duty.x, [2] = duty.z } }
            player.getQuest = function() return run.valid and run or nil end
            player.getPrivateArea = function(self) return self.privateArea end
            player.getCharVar = function() return duty.from end
            player.isDead = function(self) return self.dead end
            player.getPos = function(self) return self.pos end
            player.getActorInInstance = function(_, actorId) return actorId == mob.actorId and mob or nil end
            local area = { contentAreaId = 1, runId = 1, mobs = { mob } }
            area.getMobs = function(self) return self.mobs end
            area.sendGameMessage = function() end
            area.contentFinished = function() rec.finishes = rec.finishes + 1 end
            local director = { addMember = function() end, startContentGroup = function() end }
            local manager =
            {
                spawnBattleNpcById = function() return mob end,
                warpToPublicArea = function() rec.ejects = rec.ejects + 1 end,
            }
            local chunk = assert(loadfile('scripts/instances/quests/' .. duty.path .. '.lua'))
            local env = setmetatable(
                {
                    getWorldManager = function() return manager end,
                    getWorldMaster = function() return { actorId = 1 } end,
                    attentionMessage = function() end,
                    sendSignal = function() rec.signals = rec.signals + 1 end,
                    bahamut = setmetatable(
                        {
                            ally = { engageTarget = function() rec.engages = rec.engages + 1 end },
                        }, { __index = bahamut }),
                }, { __index = _G })
            setfenv(chunk, env)
            bahamut.test.content.load(env)
            local content = chunk()
            content.onCreate(player, area, director)
            return
            {
                rec = rec,
                content = content,
                player = player,
                area = area,
                run = run,
                mob = mob,
                tick = function(count)
                    for _ = 1, count or 1 do content.onUpdate(player, area) end
                end,
            }
        end

        it('times out at 30 minutes with no win or progress', function()
            local w = load()
            w.tick(30 * 60 - 1)
            assert(w.rec.finishes == 0 and w.rec.transitions == 0)
            w.tick(2)
            assert(w.rec.finishes == 1 and w.rec.ejects == 1 and w.rec.signals == 0 and w.rec.transitions == 0)
        end)

        it('releases a knockout in place and aborts only once', function()
            local w = load()
            w.player.dead = true
            w.tick(2)
            w.content.onAbort(w.player, w.area)
            assert(w.rec.finishes == 1 and w.rec.ejects == 0 and w.rec.transitions == 0)
        end)

        it('rejects a replaced quest handle before testing victory', function()
            local w = load()
            w.run.valid = false
            w.mob.hp = 0
            w.area.mobs = {}
            w.player.pos[2] = -522.290
            w.tick(2)
            assert(w.rec.finishes == 1 and w.rec.transitions == 0 and w.rec.signals == 0)
        end)

        it('settles the content win once, including a kill before the first tick', function()
            local w = load()
            if duty.escape then
                w.player.pos[2] = -522.290
            else
                w.mob.hp = 0
                w.area.mobs = {}
            end

            w.tick(3)
            assert(w.rec.transitions == 1 and w.rec.finishes == 1 and w.rec.signals == 1)
            assert(w.rec.ejects == 1)
        end)

        it('does not credit an enemy removed alive or an escape at the origin', function()
            local w = load()
            w.area.mobs = {}
            w.tick(10)
            assert(w.rec.transitions == 0 and w.rec.finishes == 0 and w.rec.signals == 0)
        end)

        it('leaves a newer area untouched by an older area update or abort', function()
            local w = load()
            local newer = { contentAreaId = 2, runId = 2 }
            w.content.onCreate(w.player, newer, { addMember = function() end, startContentGroup = function() end })
            w.content.onUpdate(w.player, w.area)
            w.content.onAbort(w.player, w.area)
            assert(w.rec.finishes == 0 and w.rec.ejects == 0 and w.rec.transitions == 0)
        end)
    end)
end

describe('There Can Be Only One normal-entry walkthrough', function()
    local id = bahamut.quest.class.archer.THERE_CAN_BE_ONLY_ONE
    local previous = { bahamut.quest.class.archer.FILLING_THE_QUIVER, bahamut.quest.class.archer.THE_FOREBODING_FOREST }
    local path = 'scripts/quests/class/arc/03_There_Can_Be_Only_One.lua'

    local function newWalk(level, completed, skill)
        return start(id, level or 36, completed or previous, skill)
    end

    it('pins the retail reward and both duty directors', function()
        local quest = bahamut.test.msq.loadFixtureScript(path)
        assert(quest.settlement == 'native')
        assert(quest.rewards['completion:event'].exp == 4720 and quest.rewards['completion:event'].gil == 36000)
        assert(quest.rewards['completion:event'].items == nil and quest.rewards['completion:event'].seal_amount == nil)
        assert(quest.contentAreas.escape.director == 'Quest/QuestDirectorArc30601')
        assert(quest.contentAreas.duel.director == 'Quest/QuestDirectorArc30602')
        assert(quest.phases[0].markers[1] == 11016201 and quest.phases[6].markers[1] == 11016205)
    end)

    it('refuses an archer below level 36', function()
        nonolato(newWalk(35)):expectNoDelegatedEvent('processEventNonolatoStart'):assertNoQuest(id)
    end)

    it('refuses a different active class', function()
        nonolato(newWalk(36, nil, 3)):expectNoDelegatedEvent('processEventNonolatoStart'):assertNoQuest(id)
    end)

    it('requires The Foreboding Forest', function()
        -- The predecessor is active, so Nonolato cannot offer that quest in place of this one.
        local p = bahamut.test.walkthrough.start(
            {
                zoneId = bahamut.zone.GRIDANIA_206,
                mainSkill = 7,
                level = 36,
                gmLevel = 3,
                completed = { bahamut.quest.class.archer.FILLING_THE_QUIVER },
                quests = { { id = bahamut.quest.class.archer.THE_FOREBODING_FOREST, phase = 1 } },
            })
        nonolato(p):expectNoDelegatedEvent('processEventNonolatoStart'):assertNoQuest(id)
    end)
end)
