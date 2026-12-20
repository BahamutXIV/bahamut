-----------------------------------
-- Spec: Instance raids and the Ifrit versions
-----------------------------------

dofile('scripts/enum/actor_id.lua')
dofile('scripts/enum/battle_npc_spawn.lua')
dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/music.lua')
dofile('scripts/enum/status_effect.lua')
dofile('scripts/utils/geometry.lua')
dofile('scripts/data/instance_routes.lua')
dofile('scripts/enum/animation.lua')
dofile('scripts/data/instance_raids.lua')
dofile('scripts/globals/instance_raid.lua')
dofile('scripts/instances/quests/The_Bowl_of_Embers/ifrit.lua')

describe('Instance raid definitions', function()
    it('names a content script that the lookup routes for every raid', function()
        for key, def in pairs(bahamut.instanceRaid.defs) do
            assert(bahamut.instance.lookup[def.areaName] == def.actor, key .. ' lookup')
            assert(def.partySize >= 1 and def.partySize <= 8, key .. ' party size')
            assert(def.exit.zoneId ~= nil and def.entry.spawnType ~= nil, key .. ' entry and exit')
        end
    end)

    it('keeps each owner\'s outcome apart', function()
        local sent = {}
        local savedSend = sendSignal
        rawset(_G, 'sendSignal', function(signal) sent[#sent + 1] = signal end)
        local outcome = bahamut.instanceRaid.outcome('ifrit_hard')
        local first = { getID = function() return 1 end, settleRaidLockout = function() end }
        local second = { getID = function() return 2 end }
        outcome.signalFailure(first, 'ko')
        rawset(_G, 'sendSignal', savedSend)

        assert(outcome.pendingFailure(first) == 'ko')
        assert(outcome.pendingFailure(second) == nil)
        assert(outcome.winSignal(first) ~= outcome.winSignal(second))
        assert(sent[1] ~= outcome.winSignal(first))
        outcome.clearFailure(first)
        assert(outcome.pendingFailure(first) == nil)
    end)
end)

describe('Ifrit versions', function()
    local counts =
    {
        normal = { dummies = 9, nails = 2, images = 2, hotAir = true },
        hard = { dummies = 9, nails = 4, images = 3, hotAir = true },
        extreme = { dummies = 9, nails = 12, images = 3, hotAir = false },
    }

    for name, expected in pairs(counts) do
        it('resolves every ' .. name .. ' spawn', function()
            local config = bahamut.ifrit.variants[name]
            local spawns = config.spawns
            assert(spawns.boss ~= nil)
            for _, list in ipairs({ 'dummies', 'nails', 'images' }) do
                assert(#spawns[list] == expected[list], name .. ' ' .. list)
            end

            assert((spawns.hotAir ~= nil) == expected.hotAir)
            -- Extreme draws each nail phase from nailSets; its last set raises every nail.
            local nails = config.nailSets and config.nailSets[#config.nailSets] or config.nailsUsed
            assert(#nails == #spawns.nails)
            assert(config.searByBoss == not expected.hotAir)
        end)
    end

    it('builds a content object for each version', function()
        local outcome = bahamut.instanceRaid.outcome('ifrit_hard')
        for name in pairs(counts) do
            local content = bahamut.ifrit.newContent(name, outcome)
            assert(content.onCreate and content.onUpdate and content.onAbort)
        end

        assert(not pcall(bahamut.ifrit.newContent, 'hyper', outcome))
    end)
end)

describe('Instance raid clear objects', function()
    dofile('scripts/enum/inventory_location.lua')

    local raid = bahamut.instanceRaid

    local function newPlayer(id)
        local player = { vars = {}, keyItems = {}, ended = 0 }
        player.getID = function() return id end
        player.setCharVar = function(self, name, value) self.vars[name] = value end
        player.endEvent = function(self) self.ended = self.ended + 1 end
        player.getItemPackage = function(self)
            return
            {
                hasItem = function(_, itemId) return self.keyItems[itemId] ~= nil end,
                addItem = function(_, itemId) self.keyItems[itemId] = (self.keyItems[itemId] or 0) + 1 end,
            }
        end

        return player
    end

    local function newRun(actorId)
        local run = { key = 'ifrit_hard', ownerId = 1, opened = {}, objectIds = { actorId }, closed = false }
        raid.clearObjects[actorId] = run
        return run
    end

    it('marks every raid with a coffer with its arena centre', function()
        for key, def in pairs(raid.defs) do
            if def.coffer then
                assert(def.centre ~= nil and def.rewardItem ~= nil, key)
            end
        end

        assert(raid.defs.garuda_hard.cofferClass ~= nil)
        assert(not raid.defs.garuda_normal.coffer)
    end)

    it('pays the coffer once to each player who opens it', function()
        local run = newRun(9001)
        local animations = 0
        local coffer = { actorId = 9001, playAnimation = function() animations = animations + 1 end }
        local owner, member = newPlayer(1), newPlayer(2)
        local item = raid.defs.ifrit_hard.rewardItem

        raid.openCoffer(owner, coffer)
        raid.openCoffer(owner, coffer)
        raid.openCoffer(member, coffer)

        assert(owner.keyItems[item] == 1 and member.keyItems[item] == 1)
        assert(raid.hasCleared({ getCharVar = function(_, name) return member.vars[name] end }, 'ifrit_hard'))
        assert(animations == 2)

        run.closed = true
        local late = newPlayer(3)
        raid.openCoffer(late, coffer)
        assert(late.keyItems[item] == nil)
        raid.clearObjects[9001] = nil
    end)

    it('fills each coffer with two different weapons of its primal', function()
        for key, def in pairs(raid.defs) do
            if def.coffer then
                for _ = 1, 20 do
                    local loot = raid.drawCofferLoot(def)
                    assert(loot ~= nil and #loot == 2 and loot[1] ~= loot[2], key)
                    for _, itemId in ipairs(loot) do
                        assert(itemId >= 4020000 and itemId < 5040000, key)
                    end
                end
            end
        end

        assert(raid.drawCofferLoot(raid.defs.garuda_normal) == nil)
    end)

    it('asks the native side to release the same loot on every open', function()
        local run = newRun(9003)
        run.loot = { 4020010, 5030110 }
        local coffer = { actorId = 9003 }
        local released = {}
        local function opener(id)
            local player = newPlayer(id)
            player.releaseCofferLoot = function(_, itemIds)
                released[#released + 1] = itemIds
            end

            return player
        end

        local owner, member = opener(1), opener(2)
        raid.openCoffer(owner, coffer)
        raid.openCoffer(member, coffer)
        raid.openCoffer(owner, coffer)

        assert(#released == 3)
        for _, itemIds in ipairs(released) do
            assert(itemIds == run.loot)
        end

        local item = raid.defs.ifrit_hard.rewardItem
        assert(owner.keyItems[item] == 1 and member.keyItems[item] == 1)

        run.closed = true
        raid.openCoffer(opener(3), coffer)
        assert(#released == 3)
        raid.clearObjects[9003] = nil
    end)

    it('warps out only the participant who answers Yes at the exit', function()
        newRun(9002)
        local exitObject = { actorId = 9002 }
        local answers = { [2] = true, [3] = false }
        local asked, warped, cleared = {}, {}, 0
        local saved = { callClientFunction = callClientFunction, getWorldManager = getWorldManager }
        rawset(_G, 'callClientFunction', function(player, name)
            if name == 'clearEvent' then cleared = cleared + 1 end

            asked[#asked + 1] = name
            return answers[player:getID()]
        end)
        rawset(_G, 'getWorldManager', function()
            return { changeZone = function(_, player, _, _, _, _, _, _, _, zoneId) warped[player:getID()] = zoneId end }
        end)

        local yes, no = newPlayer(2), newPlayer(3)
        raid.useExit(yes, exitObject)
        raid.useExit(no, exitObject)

        rawset(_G, 'callClientFunction', saved.callClientFunction)
        rawset(_G, 'getWorldManager', saved.getWorldManager)
        raid.clearObjects[9002] = nil

        assert(asked[1] == 'askExit' and asked[2] == 'askExit')
        assert(warped[2] == raid.defs.ifrit_hard.exit.zoneId and warped[3] == nil)
        assert(cleared == 0)
        assert(yes.ended == 1 and no.ended == 1)
    end)

    it('records the clear for a member who follows the owner out', function()
        local saved =
        {
            waitForSignalOr = waitForSignalOr,
            waitForSignal = waitForSignal,
            kickEventContinue = kickEventContinue,
            callClientFunction = callClientFunction,
            getWorldManager = getWorldManager,
        }
        rawset(_G, 'waitForSignalOr', function(signal) return signal end)
        rawset(_G, 'waitForSignal', function() end)
        rawset(_G, 'kickEventContinue', function() end)
        rawset(_G, 'callClientFunction', function() end)
        rawset(_G, 'getWorldManager', function() return { changeZone = function() end } end)

        local member = newPlayer(2)
        member.changeMusic = function() end
        raid.runMemberOutcome('ifrit_hard', member, { ownerId = 1 })

        for name, value in pairs(saved) do rawset(_G, name, value) end

        assert(raid.hasCleared({ getCharVar = function(_, name) return member.vars[name] end }, 'ifrit_hard'))
    end)

    it('finishes an area its owner left before the next entry', function()
        local run = newRun(9003)
        run.areaId = 77
        run.ownerLeft = true
        local finished = 0
        local area = { contentFinished = function() finished = finished + 1 end }
        local owner = newPlayer(1)
        owner.getZone = function()
            return { getContentArea = function(_, areaId) return areaId == 77 and area or nil end }
        end
        local savedWorld = getWorldManager
        rawset(_G, 'getWorldManager', function() return { despawnActor = function() end } end)

        raid.forgetOwnerClears(owner, 1)

        rawset(_G, 'getWorldManager', savedWorld)
        assert(finished == 1)
        assert(run.closed and raid.clearObjects[9003] == nil)
    end)

    it('names each run\'s clear apart, so a stale resend ends no later run', function()
        local outcome = raid.outcome('ifrit_hard')
        local owner = { getID = function() return 7 end }
        raid.runSerials['ifrit_hard:7'] = 1
        local first = outcome.winSignal(owner)
        raid.runSerials['ifrit_hard:7'] = 2
        assert(outcome.winSignal(owner) ~= first)
        raid.runSerials['ifrit_hard:7'] = nil
    end)
end)

describe('Instance raid party gate', function()
    local raid = bahamut.instanceRaid

    -- A party member handle as the native resolver projects another player.
    local function member(actorId, level, war, magic, quests, timer)
        local completed = quests or { [111616] = true }
        return
        {
            actorId = actorId,
            getName = function() return 'Member ' .. actorId end,
            getServerTime = function() return 1000 end,
            hasCompletedQuest = function(_, questId) return completed[questId] == true end,
            getContentTimer = function() return timer or 0 end,
            getLevel = function() return level end,
            isDiscipleOfWar = function() return war end,
            isDiscipleOfMagic = function() return magic end,
            getCharVar = function() return 0 end,
        }
    end

    local function speaker(entrants)
        local player = member(1, 50, true, false)
        player.messages = 0
        player.getPartyEntrants = function() return entrants end
        player.sendGameMessage = function(self) self.messages = self.messages + 1 end
        return player
    end

    it('checks every member\'s own level and discipline', function()
        local cases =
        {
            { member(2, 45, true, false),  true },
            { member(2, 50, false, true),  true },
            { member(2, 44, true, false),  false },
            { member(2, 50, false, false), false },
        }
        for index, row in ipairs(cases) do
            local ids = raid.getEntrants(speaker({ row[1] }), 'ifrit_hard', true)
            if row[2] then
                assert(ids ~= nil and #ids == 1 and ids[1] == 2, 'case ' .. index .. ' should admit the member')
            else
                assert(ids == nil, 'case ' .. index .. ' should refuse the party')
            end
        end
    end)

    it('tells the speaker when a member falls short', function()
        local saved = getWorldMaster
        rawset(_G, 'getWorldMaster', function() return {} end)
        local player = speaker({ member(2, 30, true, false) })
        local ids = raid.getEntrants(player, 'ifrit_hard', false)
        rawset(_G, 'getWorldMaster', saved)

        assert(ids == nil)
        assert(player.messages == 1, 'the speaker should get one refusal')
    end)

    it('admits any company\'s It Kills with Fire to Ifrit Hard and none without one', function()
        for _, questId in ipairs({ 111416, 111616, 111816 }) do
            local entrant = member(2, 50, true, false, { [questId] = true })
            assert(raid.getEntrants(speaker({ entrant }), 'ifrit_hard', true) ~= nil, tostring(questId))
        end

        assert(raid.getEntrants(speaker({ member(2, 50, true, false, {}) }), 'ifrit_hard', true) == nil)
        assert(raid.getEntrants(speaker({ member(2, 50, true, false, {}) }), 'garuda_hard', true) ~= nil)
    end)

    it('locks a member out of that raid until the timer ends', function()
        for _, row in ipairs({ { 1001, false }, { 1000, true } }) do
            local entrant = member(2, 50, true, false, nil, row[1])
            local ids = raid.getEntrants(speaker({ entrant }), 'ifrit_hard', true)
            assert((ids ~= nil) == row[2], 'timer ' .. row[1])
        end
    end)

    it('arms the 5 minute abandonment timer for a timer raid only', function()
        local armed = {}
        local owner =
        {
            armRaidLockout = function(_, slot, seconds) armed[#armed + 1] = { slot, seconds } end,
        }
        raid.outcome('ifrit_hard').started(owner)
        raid.outcome('ifrit_extreme').started(owner)
        raid.outcome('garuda_normal').started(owner)

        assert(#armed == 2)
        assert(armed[1][1] == 2 and armed[1][2] == 300)
        assert(armed[2][1] == 13 and armed[2][2] == 300)
    end)

    it('settles 15 minutes on a win and 5 on a failure, and none for a quest raid', function()
        local settled = {}
        local owner =
        {
            getID = function() return 7 end,
            settleRaidLockout = function(_, slot, seconds) settled[#settled + 1] = { slot, seconds } end,
        }
        local savedSend = sendSignal
        rawset(_G, 'sendSignal', function() end)
        raid.outcome('ifrit_hard').won(owner)
        raid.outcome('garuda_hard').signalFailure(owner, 'ko')
        raid.outcome('garuda_normal').won(owner)
        raid.outcome('garuda_normal').signalFailure(owner, 'time')
        raid.outcome('garuda_hard').clearFailure(owner)
        raid.outcome('garuda_normal').clearFailure(owner)
        rawset(_G, 'sendSignal', savedSend)

        assert(#settled == 2)
        assert(settled[1][1] == 2 and settled[1][2] == 900)
        assert(settled[2][1] == 10 and settled[2][2] == 300)
    end)
end)
