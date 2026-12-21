-----------------------------------
-- Spec: Behest lifecycle through real sol2 runtime bindings
-----------------------------------

describe('behest lifecycle', function()
    local playerId = 0x100

    local function call(result, name)
        assert(result.succeeded, result.errorName)
        for index = 1, #result.clientSends do
            local packet = result.clientSends[index]
            if packet.opcode == 0x130 then
                local actual = ''
                for offset = 0x2A, 0x49 do
                    local byte = packet.payload[offset]
                    if byte == 0 then
                        break
                    end

                    actual = actual .. string.char(byte)
                end

                if actual == name then
                    return packet.payload
                end
            end
        end

        error('Missing client function ' .. name)
    end

    local function timer(result, selector)
        for index = 1, #result.clientSends do
            local packet = result.clientSends[index]
            if packet.opcode == 0x193 and packet.payload[1] == selector then
                return packet.payload[5] + packet.payload[6] * 0x100 +
                    packet.payload[7] * 0x10000 + packet.payload[8] * 0x1000000
            end
        end

        error('Missing timer endpoint')
    end

    local function start()
        local fixture = bahamut.test.newBehest()
        assert(fixture:visit(playerId).eligible)
        assert(fixture:join(playerId))
        assert(not fixture:join(playerId))
        fixture:tick(1980)
        assert(fixture:visit(playerId).phase == 1)
        assert(fixture:areas() == 1)
        return fixture
    end

    it('signs up, starts and advances both waves', function()
        local fixture = start()
        fixture:defeatWave()
        assert(fixture:visit(playerId).phase == 1)
        fixture:defeatWave()
        assert(fixture:visit(playerId).reward)
    end)

    it('keeps recruitment open after cancelling a sign-up', function()
        local fixture = bahamut.test.newBehest()
        assert(fixture:join(playerId))
        assert(fixture:leave(playerId))
        assert(fixture:visit(playerId).eligible)
        assert(fixture:join(playerId))
    end)

    it('dispatches a real warden event through the native player handle', function()
        local fixture = bahamut.test.newBehest()
        call(fixture:talk(), 'eventTalkRequestJoin')
    end)

    it('grants the successful reward exactly once', function()
        local fixture = start()
        fixture:defeatWave()
        fixture:defeatWave()
        local gil = fixture:gil()
        local experience = fixture:experience()
        assert(fixture:claim(playerId))
        assert(fixture:gil() == gil + 100)
        assert(fixture:experience() == experience + 100)
        assert(not fixture:claim(playerId))
        assert(fixture:gil() == gil + 100)
        assert(fixture:experience() == experience + 100)
    end)

    it('keeps the place on KO but refuses the claim while knocked out', function()
        local fixture = start()
        fixture:knockOut()
        assert(fixture:areas() == 1)
        assert(fixture:visit(playerId).registered)
        fixture:defeatWave()
        fixture:defeatWave()
        assert(not fixture:claim(playerId))
    end)

    it('runs the full thirty minutes past the schedule rollover', function()
        local fixture = start()
        fixture:tick(3180)
        assert(fixture:areas() == 1)
        fixture:tick(3600)
        assert(fixture:areas() == 1)
        assert(fixture:visit(playerId).phase == 1)
        assert(fixture:visit(playerId).cycle == 1800)
        fixture:tick(3779)
        assert(fixture:areas() == 1)
        fixture:tick(3780)
        assert(fixture:areas() == 0)
        assert(not fixture:claim(playerId))
    end)

    it('abandons and cleans content', function()
        local fixture = start()
        assert(fixture:leave(playerId))
        assert(fixture:areas() == 0)
        assert(not fixture:claim(playerId))
    end)

    it('cleans content when the participant disconnects', function()
        local fixture = start()
        fixture:depart(true)
        assert(fixture:areas() == 0)
    end)

    it('cleans content on zone departure', function()
        local fixture = start()
        fixture:depart(false)
        assert(fixture:areas() == 0)
    end)

    it('keeps the reward window across the schedule rollover', function()
        local fixture = start()
        fixture:tick(3500)
        fixture:defeatWave()
        fixture:defeatWave()
        fixture:tick(3600)
        assert(fixture:visit(playerId).reward)
        assert(fixture:claim(playerId))
        fixture:tick(3800)
        assert(fixture:areas() == 0)
    end)

    it('refuses outside the entry window', function()
        local fixture = bahamut.test.newBehest()
        fixture:visit(playerId)
        fixture:tick(1980)
        assert(not fixture:join(playerId))
    end)

    it('refuses the thirty-third participant', function()
        local fixture = bahamut.test.newBehest()
        assert(fixture:join(playerId))
        for index = 1, 32 do
            fixture:addPlayer(playerId + index)
            assert(fixture:join(playerId + index) == (index < 32))
        end

        assert(fixture:visit(playerId).participants == 32)
    end)

    it('opens the promoted Join endpoint and accepts one current confirmation', function()
        local fixture = bahamut.test.newBehest()
        call(fixture:talk(), 'eventTalkRequestJoin')
        assert(fixture:visit(playerId).placeNameId == 1005)
        assert(fixture:visit(playerId).recommendedLevel == 10)
        call(fixture:reply(1), 'eventTalkStep01')
        assert(fixture:visit(playerId).registered)
        assert(fixture:reply(0).succeeded)
    end)

    -- The runner collects database fixtures between test cases.
    for _, answer in ipairs(
        {
            { choice = 2,  name = 'declined' },
            { choice = -3, name = 'widget cancel' },
            { choice = 0,  name = 'default' },
            { choice = 3,  name = 'retry' },
        }) do
        it('does not admit a ' .. answer.name .. ' Join answer', function()
            local choice = answer.choice
            local fixture = bahamut.test.newBehest()
            call(fixture:talk(), 'eventTalkRequestJoin')
            local expected = choice == 2 and 'eventTalkStep02' or 'eventTalkCancel'
            call(fixture:reply(choice), expected)
            assert(not fixture:visit(playerId).registered)
            assert(fixture:reply(0).succeeded)
        end)
    end

    it('retains the calibrated boolean confirmation binding', function()
        local fixture = bahamut.test.newBehest()
        call(fixture:talk(), 'eventTalkRequestJoin')
        call(fixture:replyBoolean(true), 'eventTalkStep01')
        assert(fixture:visit(playerId).registered)
        assert(fixture:reply(0).succeeded)
    end)

    it('refuses stale confirmation after rollover', function()
        local fixture = bahamut.test.newBehest()
        call(fixture:talk(), 'eventTalkRequestJoin')
        fixture:tick(3600)
        call(fixture:reply(1), 'eventTalkCancel')
        assert(not fixture:visit(playerId).registered)
        assert(fixture:reply(0).succeeded)
    end)

    it('refuses a positive confirmation after the roster fills', function()
        local fixture = bahamut.test.newBehest()
        call(fixture:talk(), 'eventTalkRequestJoin')
        for id = playerId + 1, playerId + 32 do
            fixture:addPlayer(id)
            assert(fixture:join(id))
        end

        call(fixture:reply(1), 'eventTalkStep03')
        assert(not fixture:visit(playerId).registered)
        assert(fixture:reply(0).succeeded)
    end)

    it('uses Cancel result 2 for withdrawal', function()
        local fixture = bahamut.test.newBehest()
        assert(fixture:join(playerId))
        call(fixture:talk(), 'eventTalkRequestCancel')
        call(fixture:reply(1), 'eventTalkCancel')
        assert(fixture:visit(playerId).registered)
        assert(fixture:reply(0).succeeded)
        call(fixture:talk(), 'eventTalkRequestCancel')
        call(fixture:reply(2), 'eventTalkCancel')
        assert(not fixture:visit(playerId).registered)
        assert(fixture:reply(0).succeeded)
    end)

    it('uses GiveUp result 1 for withdrawal', function()
        local fixture = start()
        call(fixture:talk(), 'eventTalkRequestGiveUp')
        call(fixture:reply(2), 'eventTalkCancel')
        assert(fixture:visit(playerId).registered)
        assert(fixture:reply(0).succeeded)
        call(fixture:talk(), 'eventTalkRequestGiveUp')
        call(fixture:reply(1), 'eventTalkCancel')
        -- The warden handler leaves teardown to the map tick.
        fixture:tick(1980)
        assert(fixture:areas() == 0)
        assert(fixture:reply(0).succeeded)
    end)

    it('uses End result 2 to collect once and remain', function()
        local fixture = start()
        fixture:defeatWave()
        fixture:defeatWave()
        local gil = fixture:gil()
        call(fixture:talk(), 'eventTalkRequestEnd')
        assert(fixture:reply(2).succeeded)
        -- Bearded Rock pays 256 gil. A solo roster keeps 72 percent.
        assert(fixture:gil() == gil + 184)
        assert(not fixture:finish(2))
        assert(fixture:areas() == 1)
    end)

    for _, answer in ipairs(
        {
            { choice = 3,  name = 'refusal' },
            { choice = -3, name = 'widget cancel' },
            { choice = 0,  name = 'default' },
        }) do
        it('preserves End rewards for ' .. answer.name, function()
            local fixture = start()
            fixture:defeatWave()
            fixture:defeatWave()
            local gil = fixture:gil()
            call(fixture:talk(), 'eventTalkRequestEnd')
            assert(fixture:reply(answer.choice).succeeded)
            assert(fixture:gil() == gil)
            assert(fixture:visit(playerId).reward)
        end)
    end

    it('preserves End rewards for expired confirmation', function()
        local fixture = start()
        fixture:defeatWave()
        fixture:defeatWave()
        local gil = fixture:gil()
        call(fixture:talk(), 'eventTalkRequestEnd')
        fixture:tick(2280)
        assert(fixture:reply(2).succeeded)
        assert(fixture:gil() == gil)
    end)

    it('returns through the native End owner after collecting', function()
        local fixture = start()
        fixture:defeatWave()
        fixture:defeatWave()
        call(fixture:talk(), 'eventTalkRequestEnd')
        call(fixture:reply(1), 'eventTalkCancel')
        assert(fixture:reply(0).succeeded)
        -- The warden handler leaves teardown to the map tick.
        fixture:tick(1980)
        assert(fixture:areas() == 0)
        assert(not fixture:finish(1))
    end)

    it('emits independent normal and company timer scalars', function()
        local fixture = bahamut.test.newBehest()
        fixture:setCompanyTimer(100000)
        fixture:visit(playerId)
        local packets = fixture:drain()
        assert(timer(packets, 0x10) == 0)
        assert(timer(packets, 0x11) == 98200)
        fixture:setCompanyTimer(0)
        fixture:visit(playerId)
        assert(timer(fixture:drain(), 0x11) == 0xFFFFFFFF)
        fixture:setCompanyTimer(100000)
        assert(fixture:join(playerId))
        fixture:drain()
        fixture:tick(1980)
        -- The start publishes no timers. The next warden visit does.
        fixture:visit(playerId)
        packets = fixture:drain()
        -- The 25-minute cooldown runs from the sign-up at 1800.
        assert(timer(packets, 0x10) == 1320)
        assert(timer(packets, 0x11) == 98020)
    end)

    it('keeps battle registration after a late Cancel answer', function()
        local fixture = bahamut.test.newBehest()
        assert(fixture:join(playerId))
        call(fixture:talk(), 'eventTalkRequestCancel')
        fixture:tick(1980)
        call(fixture:reply(2), 'eventTalkCancel')
        assert(fixture:visit(playerId).registered)
        assert(fixture:visit(playerId).phase == 1)
        assert(fixture:areas() == 1)
        assert(fixture:reply(0).succeeded)
    end)

    it('keeps new rewards after a late GiveUp answer', function()
        local fixture = start()
        call(fixture:talk(), 'eventTalkRequestGiveUp')
        fixture:defeatWave()
        fixture:defeatWave()
        call(fixture:reply(1), 'eventTalkCancel')
        assert(fixture:visit(playerId).reward)
        assert(fixture:reply(0).succeeded)
    end)

    it('pays at the completion warp point and returns to the camp', function()
        local fixture = start()
        fixture:defeatWave()
        fixture:defeatWave()
        local warp = fixture:warpPoint()
        assert(warp ~= 0)
        local gil = fixture:gil()
        call(fixture:talkTo(warp), 'eventGuildleveReward')
        assert(fixture:gil() == gil + 184)
        call(fixture:reply(0), 'eventTalkGuildleveWarp')
        assert(fixture:reply(3).succeeded)
        assert(not fixture:visit(playerId).reward)
        -- The point's handler leaves teardown to the map tick.
        fixture:tick(1981)
        assert(fixture:areas() == 0)
        assert(fixture:warpPoint() == 0)
    end)

    it('shows the stock level hint to an entrant below the floor', function()
        local fixture = bahamut.test.newBehest()
        fixture:setLevel(playerId, 9)
        local result = fixture:talk()
        call(result, 'eventTalkCancel')
        local hinted = false
        for index = 1, #result.clientSends do
            local opcode = result.clientSends[index].opcode
            -- The game message families span opcodes 0x157 to 0x16A.
            hinted = hinted or (opcode >= 0x157 and opcode <= 0x16A)
        end

        assert(hinted)
    end)

    it('preserves another participant reward after End returns the owner', function()
        local fixture = bahamut.test.newBehest()
        local other = 0x101
        fixture:addPlayer(other)
        assert(fixture:join(playerId))
        assert(fixture:join(other))
        fixture:tick(1980)
        fixture:assist(other)
        -- Two entrants scale the three targets to four, in waves of two, one and one.
        fixture:defeatWave()
        fixture:defeatWave()
        fixture:defeatWave()
        call(fixture:talk(), 'eventTalkRequestEnd')
        call(fixture:reply(1), 'eventTalkCancel')
        assert(fixture:reply(0).succeeded)
        -- The warden handler leaves teardown to the map tick.
        fixture:tick(1981)
        assert(fixture:areas() == 0)
        assert(fixture:visit(other).reward)
        assert(fixture:claim(other))
        assert(not fixture:claim(other))
    end)
end)

describe('behest content script', function()
    -- A class id no camp uses, so the shipped tables stay untouched.
    local siteId = 1
    local content
    local spawned
    local completed
    local nextRunId = 0

    local function newPlayer()
        return
        {
            getBehestSite = function()
                return { wardenClassId = siteId, recommendedLevel = 5, participants = 1, averageLevel = 10 }
            end,
            spawnBehestWave = function(_, wave)
                spawned[#spawned + 1] = #wave.mobs
                return true
            end,
            completeBehest = function()
                completed = completed + 1
                return true
            end,
        }
    end

    local function newArea()
        nextRunId = nextRunId + 1
        return { runId = nextRunId }
    end

    -- One objective of three targets: two points in the nearer area, one in the farther.
    local function testSite()
        return
        {
            origin = { x = 0, y = 0, z = 0 },
            pools = { { min = 1, max = 1, objectives = { { classId = 2205702, min = 3, max = 3, cost = 1 } } } },
            circles =
            {
                { x = 40, y = 0, z = 0, points = { { 40, 0, 0 } } },
                { x = 0,  y = 0, z = 0, points = { { 2, 0, 0 }, { -2, 0, 0 } } },
            },
        }
    end

    before_each(function()
        require('data/behests')
        require('globals/behest')
        content = dofile('scripts/behests/standard.lua')
        spawned = {}
        completed = 0
        bahamut.behests.sites[siteId] = testSite()
    end)

    teardown(function()
        bahamut.behests.sites[siteId] = nil
    end)

    it('routes the waves from the camp and then completes', function()
        local player = newPlayer()
        local area = newArea()
        content.onCreate(player, area, nil)
        assert(#spawned == 1 and spawned[1] == 2)
        content.onWaveCleared(player, area, nil)
        assert(#spawned == 2 and spawned[2] == 1)
        assert(completed == 0)
        content.onWaveCleared(player, area, nil)
        assert(completed == 1 and #spawned == 2)
    end)

    it('rolls objectives, markers and the final level step', function()
        local waves = Behest.roll(testSite(), { participants = 1, recommendedLevel = 5, averageLevel = 10 })
        assert(#waves == 2)
        local objective = waves[1].objectives[1]
        assert(#waves[1].objectives == 1 and objective.classId == 2205702 and objective.count == 3)
        assert(waves[1].marker.x == 2 or waves[1].marker.x == -2)
        assert(waves[2].marker.x == 40)
        assert(waves[1].mobs[1].level == 10 and waves[2].mobs[1].level == 11)
        assert(waves[1].hpScale == 1)
    end)

    it('scales a fixed-level objective by roster and the final wave', function()
        local site = testSite()
        site.pools[1].objectives[1].minLevel = 10
        site.pools[1].objectives[1].maxLevel = 10
        -- Four entrants add a level to the fixed 10, and the last wave one more.
        local waves = Behest.roll(site, { participants = 4, recommendedLevel = 5, averageLevel = 3 })
        assert(#waves > 1)
        assert(waves[1].mobs[1].level == 11)
        assert(waves[#waves].mobs[1].level == 12)
    end)

    it('skips a camp without encounter tables', function()
        bahamut.behests.sites[siteId] = nil
        content.onCreate(newPlayer(), newArea(), nil)
        assert(#spawned == 0 and completed == 0)
    end)

    it('keeps the run when another host continues it', function()
        local area = newArea()
        content.onCreate(newPlayer(), area, nil)
        local run = bahamut.content.runs[area.runId]
        assert(run and run.wave == 1)
        content.onWaveCleared(newPlayer(), area, nil)
        assert(bahamut.content.runs[area.runId] == run and run.wave == 2)
    end)

    it('clears the run when the encounter is destroyed', function()
        local player = newPlayer()
        local area = newArea()
        content.onCreate(player, area, nil)
        assert(bahamut.content.runs[area.runId])
        content.onDestroy(player, area, nil)
        assert(bahamut.content.runs[area.runId] == nil)
        content.onDestroy(player, area, nil)
    end)

    it('leaves a cleared wave unanswered when no run exists', function()
        content.onWaveCleared(newPlayer(), newArea(), nil)
        assert(#spawned == 0 and completed == 0)
    end)
end)

describe('behest scaling and rewards', function()
    before_each(function()
        require('data/behests')
        require('globals/behest')
    end)

    local function visit(fields)
        local result = { siteLevel = 5, level = 10, uncleared = 0, startParticipants = 1, clearSeconds = 600 }
        for key, value in pairs(fields) do
            result[key] = value
        end

        return result
    end

    it('raises enemy levels by roster and caps them', function()
        assert(Behest.enemyLevel(5, 10, 1, false) == 10)
        assert(Behest.enemyLevel(5, 10, 4, false) == 11)
        assert(Behest.enemyLevel(5, 10, 8, false) == 14)
        -- The final wave stays one level above the others at the cap.
        assert(Behest.enemyLevel(5, 10, 8, true) == 15)
        assert(Behest.enemyLevel(5, 14, 4, false) == 14)
        assert(Behest.enemyLevel(5, 14, 4, true) == 15)
        assert(Behest.enemyLevel(5, 3, 1, true) == 6)
    end)

    it('scales count and health by roster', function()
        assert(Behest.enemyCount(3, 1) == 3)
        assert(Behest.enemyCount(10, 8) == 24)
        assert(Behest.hpScale(8) == 1.35)
        assert(Behest.hpScale(12) == 1.45)
    end)

    it('pays gil by roster and uncleared cycles', function()
        assert(Behest.gil({}, visit({})) == 184)
        assert(Behest.gil({}, visit({ startParticipants = 8, uncleared = 2 })) == 282)
        assert(Behest.gil({ gil = 1373 }, visit({ startParticipants = 8 })) == 1373)
    end)

    it('pays EXP by clear time, level and roster', function()
        assert(Behest.exp(visit({})) == 1948)
        assert(Behest.exp(visit({ startParticipants = 8, clearSeconds = 601 })) == 2415)
        assert(Behest.exp(visit({ startParticipants = 8, level = 16 })) == 1353)
        assert(Behest.exp(visit({ startParticipants = 12 })) == 2813)
        assert(Behest.exp(visit({ startParticipants = 8, siteLevel = 35, level = 30, clearSeconds = 601 })) == 5851)
        assert(Behest.exp(visit({ startParticipants = 8, siteLevel = 10, level = 7, clearSeconds = 601 })) == 2933)
        assert(Behest.exp(visit({ siteLevel = 20 })) == 0)
    end)
end)
