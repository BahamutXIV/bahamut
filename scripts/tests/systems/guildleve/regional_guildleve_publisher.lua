-----------------------------------
-- Spec: Regional Guildleve Publisher Faction Route
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/display_name.lua')

describe('regional Guildleve publisher faction route', function()
    local function offer(id, level)
        return
        {
            guildleveId = id,
            generation = '5',
            attemptState = 0,
            previouslyCompleted = false,
            faction = 1,
            level = level,
            rewardItem1 = 1000001,
            rewardQuantity1 = 100,
            rewardItem2 = 0,
            rewardQuantity2 = 0,
        }
    end

    local function factionVisit()
        return
        {
            allowance = 8,
            nextBoundaryUtc = 140400,
            firstPack = 0,
            lastPack = 0,
            credits = { [1] = 40, [2] = 5, [3] = 0 },
            faction =
            {
                [1] = { firstPack = 61, lastPack = 64 },
                [2] = { firstPack = 71, lastPack = 74 },
                [3] = { firstPack = 0, lastPack = 0 },
            },
            packs =
            {
                [61] = { [1] = offer(1001, 20), [2] = offer(1002, 20), [3] = offer(1003, 20) },
                [62] = { [1] = offer(1004, 30) },
                [64] = { [1] = offer(1009, 40), [2] = offer(1011, 50), [4] = offer(1014, 50), [6] = offer(1017, 50) },
                [74] = { [1] = offer(1111, 50), [2] = offer(1114, 50) },
            },
        }
    end

    -- replies lists { functionName, ...results } in the exact order the client is asked.
    local function run(replies, playerFields)
        local chunk = assert(loadfile('scripts/actor_templates/populace/PopulaceGuildlevePublisher.lua'))
        local log = {}
        local player =
        {
            visitGuildlevePublisher = function() return factionVisit() end,
            getServerTime = function() return 100000 end,
            getLevel = function() return 37 end,
            sendMessage = function(_self, _channel, _sender, message) log[#log + 1] = { 'message', message } end,
            sendGameMessage = function(_self, _sender, id, _channel, ...) log[#log + 1] = { 'game', id, ... } end,
            endEvent = function() log[#log + 1] = { 'end' } end,
            acceptGuildlevePublisherOffer = function(_self, packId, position, id)
                log[#log + 1] = { 'accept', packId, position, id }
                return { allowance = 7, charged = true }
            end,
        }
        player.sendGameMessageLocalizedDisplayName = function(_self, _owner, row, channel, speaker)
            log[#log + 1] = { 'say', row, channel, speaker }
        end
        for name, value in pairs(playerFields or {}) do player[name] = value end

        local step = 0
        local env = setmetatable(
            {
                getWorldMaster = function() return 'world' end,
                getGuildleveData = function() return { favorCount = 10 } end,
                callClientFunction = function(owner, functionName, ...)
                    assert(owner == player)
                    step = step + 1
                    local reply = replies[step]
                    assert(reply ~= nil and reply[1] == functionName,
                        'unexpected client call ' .. functionName .. ' at step ' .. step)
                    log[#log + 1] = { 'client', functionName, ... }
                    return unpack(reply, 2)
                end,
            }, { __index = _G })
        setfenv(chunk, env)
        chunk().onEventStarted(player, { getActorClassId = function() return 1000457 end })
        assert(step == #replies, 'the client script was not fully consumed')
        return log
    end

    local function entries(log, kind, detail)
        local found = {}
        for _, entry in ipairs(log) do
            if entry[1] == kind and (detail == nil or entry[2] == detail) then found[#found + 1] = entry end
        end

        return found
    end

    it('opens the menu with the player level and the faction balances', function()
        local log = run({ { 'eventTalkType', 8 } })
        local menu = entries(log, 'client', 'eventTalkType')[1]
        assert(menu[3] == 37, 'A1 is the player level')
        assert(menu[5] == 40 and menu[6] == 5 and menu[7] == 0, 'A3-A5 are the three faction balances')
        assert(menu[11] == 8, 'A9 stays the allowance')
    end)

    it('shows only the chosen level directly as cards and accepts from the original pack position', function()
        local log = run(
            {
                { 'eventTalkType',      0x29, 30 },
                { 'eventTalkCard',      1 },
                { 'eventTalkDetail',    true },
                { 'eventTalkAfterOffer' },
                { 'eventTalkCard',      -1 },
                { 'eventTalkType',      8 },
            })
        assert(#entries(log, 'client', 'eventTalkPack') == 0, 'faction cards skip the pack choice')
        local cards = entries(log, 'client', 'eventTalkCard')[1]
        assert(cards[3] == 1004 and cards[4] == nil, 'only the level 30 card is shown')
        local accepted = entries(log, 'accept')[1]
        assert(accepted[2] == 62 and accepted[3] == 1 and accepted[4] == 1004)
        local detail = entries(log, 'client', 'eventTalkDetail')[1]
        assert(detail[11] == nil, 'a non-nil A9 makes the publisher quote a history bonus')
        assert(detail[4] == 1 and detail[9] == 10, 'slot 2 is the faction and slot 7 the evaluation value')
    end)

    it('keeps the original positions when the level filter leaves holes', function()
        local log = run(
            {
                { 'eventTalkType',      0x29, 50 },
                { 'eventTalkCard',      6 },
                { 'eventTalkDetail',    true },
                { 'eventTalkAfterOffer' },
                { 'eventTalkCard',      -1 },
                { 'eventTalkType',      8 },
            })
        local cards = entries(log, 'client', 'eventTalkCard')[1]
        assert(cards[3] == nil, 'the level 40 card in position 1 is filtered out')
        assert(cards[4] == 1011 and cards[5] == nil and cards[6] == 1014 and cards[7] == nil and cards[8] == 1017)
        local accepted = entries(log, 'accept')[1]
        assert(accepted[2] == 64 and accepted[3] == 6 and accepted[4] == 1017, 'the accept names the original position')
    end)

    it('falls back to level 20 when the submenu returns no level', function()
        local log = run(
            {
                { 'eventTalkType', 0x29 },
                { 'eventTalkCard', nil },
                { 'eventTalkType', 8 },
            })
        local cards = entries(log, 'client', 'eventTalkCard')[1]
        assert(cards[3] == 1001 and cards[4] == 1002 and cards[5] == 1003)
    end)

    it('returns to the menu when the chosen level has no cards', function()
        run({ { 'eventTalkType', 0x2A, 20 }, { 'eventTalkType', 0x2B, 20 }, { 'eventTalkType', 8 } })
    end)

    it('shows the fixed card set of a faction special result', function()
        local log = run(
            {
                { 'eventTalkType', 48 },
                { 'eventTalkCard', -1 },
                { 'eventTalkType', 8 },
            })
        local cards = entries(log, 'client', 'eventTalkCard')[1]
        assert(cards[4] == nil and cards[6] == nil and cards[8] == 1017, 'result 48 shows the Broken Blade 1017 set only')
    end)

    it('shows each faction set in turn for a shared special result', function()
        local log = run(
            {
                { 'eventTalkType', 47 },
                { 'eventTalkCard', -1 },
                { 'eventTalkCard', -1 },
                { 'eventTalkType', 8 },
            })
        local cards = entries(log, 'client', 'eventTalkCard')
        assert(#cards == 2)
        assert(cards[1][4] == nil and cards[1][6] == 1014, 'Broken Blade first')
        assert(cards[2][3] == nil and cards[2][4] == 1114, 'then Azeyma\'s Shields')
    end)

    describe('a held failed card', function()
        -- The first visit holds 1004 as Failed. A visit read after a return shows it fresh.
        local function failedRun(replies, returnResult)
            local returned = { visits = 0 }
            local log = run(replies,
                {
                    visitGuildlevePublisher = function()
                        returned.visits = returned.visits + 1
                        local visit = factionVisit()
                        if returned.visits == 1 then
                            visit.packs[62][1].attemptState = 3
                        end

                        return visit
                    end,
                    returnRegionalGuildleve = function(_self, id)
                        returned[#returned + 1] = id
                        return returnResult
                    end,
                    acceptGuildlevePublisherOffer = function(_self, packId, position, id, generation, confirmed, retry)
                        returned.accept = { packId, position, id, retry }
                        return { allowance = 7, charged = true }
                    end,
                })
            return returned, log
        end

        it('returns the failed leve when the retry is declined and the abandon confirmed', function()
            local returned = failedRun(
                {
                    { 'eventTalkType',        0x29, 30 },
                    { 'eventTalkCard',        1 },
                    { 'eventTalkDetail',      true },
                    { 'askRetryRegionalleve', 2,    1 },
                    { 'eventTalkType',        8 },
                }, true)
            assert(#returned == 1 and returned[1] == 1004, 'the failed leve is returned')
            assert(returned.accept == nil, 'a return does not accept the card again')
            assert(returned.visits == 2, 'the freed slot re-reads the visit and reopens the menu')
        end)

        it('offers a fresh accept on the returned card from the re-read visit', function()
            local returned = failedRun(
                {
                    { 'eventTalkType',        0x29, 30 },
                    { 'eventTalkCard',        1 },
                    { 'eventTalkDetail',      true },
                    { 'askRetryRegionalleve', 2,    1 },
                    { 'eventTalkType',        0x29, 30 },
                    { 'eventTalkCard',        1 },
                    { 'eventTalkDetail',      true },
                    { 'eventTalkAfterOffer' },
                    { 'eventTalkCard',        -1 },
                    { 'eventTalkType',        8 },
                }, true)
            assert(returned.accept ~= nil and returned.accept[3] == 1004 and returned.accept[4] == false,
                'the second choice is a fresh accept, not a retry')
        end)

        it('closes the event when the visit cannot be read after a return', function()
            local visits = 0
            local log = run(
                {
                    { 'eventTalkType',        0x29, 30 },
                    { 'eventTalkCard',        1 },
                    { 'eventTalkDetail',      true },
                    { 'askRetryRegionalleve', 2,    1 },
                },
                {
                    visitGuildlevePublisher = function()
                        visits = visits + 1
                        if visits > 1 then return nil end

                        local visit = factionVisit()
                        visit.packs[62][1].attemptState = 3
                        return visit
                    end,
                    returnRegionalGuildleve = function() return true end,
                })
            assert(#entries(log, 'message', 'The guildleve allowance service is unavailable.') == 1)
            assert(#entries(log, 'end') == 1, 'the stale card is not shown again')
        end)

        it('keeps the failed leve when the abandon prompt is declined', function()
            local returned = failedRun(
                {
                    { 'eventTalkType',        0x29, 30 },
                    { 'eventTalkCard',        1 },
                    { 'eventTalkDetail',      true },
                    { 'askRetryRegionalleve', 2,    2 },
                    { 'eventTalkCard',        -1 },
                    { 'eventTalkType',        8 },
                }, true)
            assert(#returned == 0 and returned.accept == nil)
        end)

        it('still retries on result 1', function()
            local returned = failedRun(
                {
                    { 'eventTalkType',        0x29, 30 },
                    { 'eventTalkCard',        1 },
                    { 'eventTalkDetail',      true },
                    { 'askRetryRegionalleve', 1 },
                    { 'eventTalkAfterOffer' },
                    { 'eventTalkCard',        -1 },
                    { 'eventTalkType',        8 },
                }, true)
            assert(#returned == 0)
            assert(returned.accept ~= nil and returned.accept[4] == true, 'result 1 is a paid retry')
        end)

        it('tells the player and does not accept when the native return refuses', function()
            local returned, log = failedRun(
                {
                    { 'eventTalkType',        0x29, 30 },
                    { 'eventTalkCard',        1 },
                    { 'eventTalkDetail',      true },
                    { 'askRetryRegionalleve', 2,    1 },
                    { 'eventTalkCard',        -1 },
                    { 'eventTalkType',        8 },
                }, false)
            assert(#returned == 1 and returned.accept == nil)
            assert(#entries(log, 'message', 'The guildleve could not be returned.') == 1)
            assert(returned.visits == 1, 'a refused return keeps the visit')
        end)
    end)

    it('speaks the clerk rows once and empties accepted slots across a two-card pack', function()
        local log = run(
            {
                { 'eventTalkType',      1 },
                { 'eventTalkPack',      204 },
                { 'eventTalkCard',      1 },
                { 'eventTalkDetail',    true },
                { 'eventTalkAfterOffer' },
                { 'eventTalkCard',      2 },
                { 'eventTalkDetail',    true },
                { 'eventTalkAfterOffer' },
                { 'eventTalkCard',      nil },
                { 'eventTalkPack',      nil },
                { 'eventTalkType',      8 },
            },
            {
                visitGuildlevePublisher = function()
                    local visit = factionVisit()
                    visit.firstPack, visit.lastPack = 204, 204
                    visit.packs = { [204] = { [1] = offer(1001, 20), [2] = offer(1002, 20) } }
                    return visit
                end,
            })
        local said = {}
        for _, entry in ipairs(entries(log, 'say')) do
            assert(entry[3] == 35 and entry[4] == 1200123, 'the clerk speaks with its own display name')
            said[#said + 1] = entry[2]
        end

        assert(table.concat(said, ',') == '13,14,21,20', 'unexpected rows ' .. table.concat(said, ','))
        local cards = entries(log, 'client', 'eventTalkCard')
        assert(cards[2][3] == 0 and cards[2][4] == 1002, 'the accepted slot reads 0')
        for position = 3, 10 do
            assert(cards[3][position] == 0, 'an emptied pack sends eight zeros')
        end

        local menus = entries(log, 'client', 'eventTalkType')
        assert(menus[1][4] == true and menus[2][4] == false, 'only the first menu greets')
    end)

    it('handles every special result from 44 to 52 without ending the event', function()
        for choice = 44, 52 do
            run({ { 'eventTalkType', choice }, { 'eventTalkType', 8 } },
                {
                    visitGuildlevePublisher = function()
                        local visit = factionVisit()
                        visit.packs = {}
                        return visit
                    end,
                })
        end
    end)
end)
