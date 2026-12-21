-----------------------------------
-- Spec: Task Board
-----------------------------------

describe('Task board production event', function()
    local function startBoard(zoneId, x, y, z)
        local p = bahamut.test.walkthrough.start({ zoneId = zoneId, x = x, y = y, z = z })
        p.boardActor = p.app:scriptActorId(zoneId, 'Task_Board')
        assert(p.boardActor ~= 0, 'the production task board must exist')
        return p
    end

    local function assertDisplay(p, name, expected)
        p:expectSucceeded():expectDelegatedEvent(name)
        local payload
        for index = 1, #p.last.clientSends do
            local packet = p.last.clientSends[index]
            assert(packet.opcode ~= 0x0131, 'display continuation must retain the event')
            if packet.opcode == 0x0130 then
                assert(payload == nil, 'each reply must advance exactly one display step')
                payload = packet.payload
            end
        end

        -- 0x0130 parameters: player actor, Noc000 actor, delegated method, operands.
        local cursor = 0x49 + 1
        for _ = 1, 2 do
            assert(payload[cursor] == 0x06, 'delegation must retain both actor operands')
            cursor = cursor + 5
        end

        assert(payload[cursor] == 0x02, 'the delegated method must be a string')
        cursor = cursor + 1
        for index = 1, #name do
            assert(payload[cursor] == string.byte(name, index), 'unexpected delegated method')
            cursor = cursor + 1
        end

        assert(payload[cursor] == 0, 'the delegated method must be NUL terminated')
        cursor = cursor + 1
        for _, value in ipairs(expected) do
            assert(payload[cursor] == 0x00, 'display operands must be int32 values')
            local actual = payload[cursor + 1] * 0x1000000 + payload[cursor + 2] * 0x10000
                + payload[cursor + 3] * 0x100 + payload[cursor + 4]
            assert(actual == value, 'unexpected display operand: ' .. tostring(actual))
            cursor = cursor + 5
        end

        assert(payload[cursor] == 0x0F, 'the display must have no extra operands')
    end

    it('displays each city guild and its two orders before reopening the menu', function()
        -- Guild selectors and operand meanings: xivl-client-scripts, Noc000.pETaskBoard*.
        local cities =
        {
            {
                zoneId = 133,
                position = { -464.770, 41.710, 183.270 },
                menu = 'pETaskBoardAskLimsa',
                guilds =
                {
                    { 30, 4040004, 1,  4030004, 1 },
                    { 31, 6080009, 1,  8070606, 1 },
                    { 36, 3010103, 6,  3011503, 6 },
                    { 41, 3011106, 10, 3011113, 10 },
                },
            },
            {
                zoneId = 175,
                position = { -50.240, 197.600, 58.940 },
                menu = 'pETaskBoardAskUldah',
                guilds =
                {
                    { 32, 5020007,  1,  10004103, 1 },
                    { 34, 8030819,  1,  8030821,  1 },
                    { 35, 3011530,  12, 3020527,  4 },
                    { 39, 10009101, 10, 10001116, 10 },
                },
            },
            {
                zoneId = 155,
                position = { 75.730, 5.500, -1201.370 },
                menu = 'pETaskBoardAskGridania',
                guilds =
                {
                    { 29, 4100604,  1,  4030706,  1 },
                    { 33, 4020107,  1,  8031514,  1 },
                    { 40, 10005403, 10, 10008106, 10 },
                },
            },
        }
        -- One application serves all cities; a second would collide on the character fixture.
        local p = startBoard(cities[1].zoneId, unpack(cities[1].position))
        for _, city in ipairs(cities) do
            if p.player:currentZoneId() ~= city.zoneId then
                assert(p.player:gotoZone(city.zoneId, unpack(city.position)))
                p.player:completeZoneIn()
                p.boardActor = p.app:scriptActorId(city.zoneId, 'Task_Board')
                assert(p.boardActor ~= 0, 'the production task board must exist')
            end

            p:trigger(p.boardActor, 'talkDefault', 'talk')
            assertDisplay(p, city.menu, {})
            for index, guild in ipairs(city.guilds) do
                p:advanceEvent(index + 1)
                assertDisplay(p, 'pETaskBoardGuild', { guild[1] })
                p:advanceEvent()
                assertDisplay(p, 'pETaskBoardOrder', { 1, guild[2], 1, guild[3] })
                p:advanceEvent()
                assertDisplay(p, 'pETaskBoardOrder', { 10, guild[4], 1, guild[5] })
                p:advanceEvent()
                assertDisplay(p, city.menu, {})
            end

            p:advanceEvent(1):expectSucceeded():expectEnd():assertZone(city.zoneId)
        end
    end)

    it('closes cancelled and invalid selectors without displaying orders', function()
        local p = startBoard(155, 75.730, 5.500, -1201.370)
        -- Gridania has only four entries, including the exit.
        for _, reply in ipairs({ {}, { 1 }, { 0 }, { 5 }, { '2' } }) do
            p:trigger(p.boardActor, 'talkDefault', 'talk')
            assertDisplay(p, 'pETaskBoardAskGridania', {})
            p:advanceEvent(reply[1]):expectSucceeded():expectEnd()
                :expectNoDelegatedEvent('pETaskBoardGuild')
                :expectNoDelegatedEvent('pETaskBoardOrder'):assertZone(155)
        end
    end)
end)
