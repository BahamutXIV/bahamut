-----------------------------------
-- Spec: Event NPC client contracts
-----------------------------------

local walkthrough = require('tests/helpers/walkthrough')

-- Other specs reload enums, and reloading one drops the helpers that globals add
-- to the same table. So this runs again wherever those tables are read.
local function loadGameTables()
    for table_, file in pairs(
        {
            item              = 'item',
            enpcClass         = 'enpc_class',
            inventoryLocation = 'inventory_location',
            invError          = 'inv_error',
            messageType       = 'message_type',
            gameMessage       = 'game_message',
        }) do
        if not bahamut[table_] then
            dofile('scripts/enum/' .. file .. '.lua')
        end
    end

    local company = bahamut.grandCompany
    if not (company and company.sealItem and company.checkSeals) then
        dofile('scripts/enum/grand_company.lua')
        dofile('scripts/globals/grand_company.lua')
    end
end

loadGameTables()

local function loadTemplate(name, callClientFunction)
    loadGameTables()

    local chunk = assert(loadfile('scripts/actor_templates/populace/' .. name .. '.lua'))
    setfenv(chunk, setmetatable(
        {
            bahamut = bahamut,
            callClientFunction = callClientFunction,
            getWorldMaster = function() return {} end,
        }, { __index = _G }))

    return chunk()
end

describe('Populace Caravan Adviser', function()
    -- The real shop helper runs in a private table, so no shared one is replaced.
    local function loadShop()
        loadGameTables()

        local tables = { shop = {} }
        for _, name in ipairs({ 'item', 'inventoryLocation', 'invError', 'messageType', 'gameMessage' }) do
            tables[name] = bahamut[name]
        end

        local chunk = assert(loadfile('scripts/globals/shop.lua'))
        setfenv(chunk, setmetatable(
            { bahamut = tables, getWorldMaster = function() return {} end },
            { __index = _G }))
        chunk()

        return tables
    end

    local function talk(menu, sale, purse)
        local tables = loadShop()
        local calls = {}
        local state = { gil = purse and purse.gil or 2250, greens = 0, messages = {} }
        local entity = loadTemplate('PopulaceCaravanAdviser', function(_player, name, price)
            calls[#calls + 1] = name
            if name == 'adviserAsk' then
                return menu
            elseif name == 'adviserSales' then
                state.price = price
                return sale
            end
        end)
        getfenv(entity.onEventStarted).bahamut = tables

        local player =
        {
            getItemPackage = function(_, location)
                return
                {
                    hasItem = function(_, id, quantity)
                        return location == tables.inventoryLocation.CURRENCY and id == tables.item.GIL and
                            state.gil >= quantity
                    end,
                    purchaseItem = function(_, id, quantity, quality, currency, price)
                        assert(location == tables.inventoryLocation.NORMAL and id == tables.item.GYSAHL_GREENS)
                        assert(quantity == 1 and quality == 1 and currency == tables.item.GIL)
                        local status = purse and purse.status or tables.invError.SUCCESS
                        if status == tables.invError.SUCCESS then
                            state.gil = state.gil - price
                            state.greens = state.greens + quantity
                        end

                        return status
                    end,
                }
            end,
            sendGameMessage = function(_, _, _, message) state.messages[#state.messages + 1] = message end,
            endEvent = function() calls[#calls + 1] = 'endEvent' end,
        }
        entity.onEventStarted(player, {}, 'talkDefault')

        return table.concat(calls, ' '), state, tables
    end

    local refused = 'adviserAsk adviserSales adviserBuyNG endEvent'

    it('sells one bunch of greens for 2250 gil', function()
        local calls, state, tables = talk(2, 1, { gil = 2300 })
        assert(calls == 'adviserAsk adviserSales adviserBuy endEvent', calls)
        assert(state.price == 2250 and state.gil == 50 and state.greens == 1)
        assert(state.messages[1] == tables.gameMessage.PURCHASE_ITEM)
    end)

    it('charges nothing when the player is short of gil', function()
        local calls, state, tables = talk(2, 1, { gil = 2249 })
        assert(calls == refused, calls)
        assert(state.gil == 2249 and state.greens == 0)
        assert(state.messages[1] == tables.gameMessage.NOT_ENOUGH_GIL)
    end)

    it('charges nothing when the greens cannot be held', function()
        local calls, state, tables = talk(2, 1, { status = bahamut.invError.FULL })
        assert(calls == refused, calls)
        assert(state.gil == 2250 and state.greens == 0)
        assert(state.messages[1] == tables.gameMessage.INVENTORY_FULL)
    end)

    it('leaves a cancelled menu to the client close', function()
        assert(talk(nil) == 'adviserAsk endEvent')
    end)

    it('closes the turn for Nothing and unmatched menu values', function()
        assert(talk(3) == 'adviserAsk adviserBuyNG endEvent', talk(3))
        assert(talk(0) == 'adviserAsk adviserBuyNG endEvent', talk(0))
    end)

    it('closes the turn for every sales answer', function()
        for _, sale in ipairs({ 2, -3, 0 }) do
            local calls, state = talk(2, sale)
            assert(calls == refused and state.gil == 2250 and state.greens == 0, calls)
        end

        assert(talk(2, nil) == 'adviserAsk adviserSales endEvent')
    end)
end)

describe('Populace Special Event Cryer', function()
    loadGameTables()

    local company = bahamut.grandCompany.MAELSTROM
    local crystal = bahamut.item.OVER_ASPECTED_CRYSTAL
    local cluster = bahamut.item.OVER_ASPECTED_CLUSTER
    local seal = bahamut.grandCompany.sealItem[company]

    local function exchange(choice, items, seals)
        local held = { [crystal] = items[crystal] or 0, [cluster] = items[cluster] or 0, [seal] = seals or 0 }
        local calls = {}
        local normal = bahamut.inventoryLocation.NORMAL
        local function package(location)
            local function owns(id)
                return (id == seal) == (location == bahamut.inventoryLocation.CURRENCY)
            end

            local function count(_, id) return owns(id) and held[id] or 0 end

            return
            {
                hasItem = function(_, id, quantity) return count(nil, id) >= (quantity or 1) end,
                getItemCount = count,
                addItem = function(_, id, quantity)
                    assert(owns(id), 'added to the wrong package')
                    held[id] = held[id] + quantity
                    return bahamut.invError.SUCCESS
                end,
                removeItem = function(_, id, quantity)
                    assert(owns(id) and location == normal, 'removed from the wrong package')
                    held[id] = held[id] - quantity
                end,
            }
        end

        local entity = loadTemplate('PopulaceSpecialEventCryer', function(_player, name)
            calls[#calls + 1] = name
            if name == 'eventTalkCrystalExchange' then
                return choice
            end
        end)
        entity.onEventStarted(
            {
                gcCurrent = company,
                gcRankLimsa = 11, -- Private Third Class, 10000 seal cap
                getItemPackage = function(_, location) return package(location) end,
                sendMessage = function() end,
                sendGameMessage = function() end,
                endEvent = function() end,
            },
            { getActorClassId = function() return bahamut.enpcClass.STORM_SERGEANT_SOLKLINSYN_2011 end },
            'talkDefault')

        return held, table.concat(calls, ' ')
    end

    local granted = 'eventTalkCrystalExchange eventTalkCrystalExchange2'

    it('consumes four crystals for 1000 seals', function()
        local held, calls = exchange(1, { [crystal] = 5 })
        assert(held[crystal] == 1 and held[seal] == 1000 and calls == granted, calls)
    end)

    it('consumes one cluster for 3000 seals', function()
        local held, calls = exchange(2, { [cluster] = 1 }, 7000)
        assert(held[cluster] == 0 and held[seal] == 10000 and calls == granted, calls)
    end)

    it('grants nothing when the player is short', function()
        local held, calls = exchange(1, { [crystal] = 3 })
        assert(held[crystal] == 3 and held[seal] == 0 and calls == 'eventTalkCrystalExchange', calls)
        held, calls = exchange(2, {})
        assert(held[seal] == 0 and calls == 'eventTalkCrystalExchange', calls)
    end)

    it('keeps the items when the seals do not fit', function()
        local held, calls = exchange(2, { [cluster] = 1 }, 7001)
        assert(held[cluster] == 1 and held[seal] == 7001)
        assert(calls == 'eventTalkCrystalExchange eventTalkCsOverflow', calls)
    end)
end)

describe('Populace NM Reward', function()
    loadGameTables()

    -- { result, item, payment, count } at the ends of each client menu band.
    local bands =
    {
        { 101, 8011709, 10004230, 1 },
        { 104, 8090807, 10004241, 1 },
        { 112, 8090507, 10004239, 1 },
        { 201, 4020010, 10011151, 10 },
        { 207, 5030110, 10011151, 10 },
        { 208, 4020112, 10011152, 10 },
        { 214, 5030036, 10011152, 10 },
        { 215, 4020407, 10011154, 40 },
        { 221, 5030407, 10011154, 40 },
    }

    local function talk(result, held, addStatus)
        local calls = {}
        local messages = {}
        local function count(id) return held[id] or 0 end

        local package =
        {
            hasItem = function(_, id, quantity) return count(id) >= quantity end,
            addItem = function(_, id, quantity, quality)
                assert(quality == 1)
                local status = addStatus or bahamut.invError.SUCCESS
                if status == bahamut.invError.SUCCESS then
                    held[id] = count(id) + quantity
                end

                return status
            end,
            removeItem = function(_, id, quantity) held[id] = count(id) - quantity end,
        }
        local entity = loadTemplate('PopulaceNMReward', function(_player, name, _self, mode)
            calls[#calls + 1] = name
            if name == 'eventTalkStep0' then
                assert(mode == 0)
                return result
            end
        end)
        entity.onEventStarted(
            {
                getItemPackage = function(_, location)
                    assert(location == bahamut.inventoryLocation.NORMAL)
                    return package
                end,
                sendGameMessage = function(_, _source, _target, message, _type, ...)
                    messages[#messages + 1] = table.concat({ message, ... }, ' ')
                end,
                endEvent = function() calls[#calls + 1] = 'endEvent' end,
            }, {}, 'talkDefault')

        return table.concat(calls, ' '), table.concat(messages, ',')
    end

    it('trades the stated payment for the chosen item', function()
        for _, band in ipairs(bands) do
            local result, item, payment, count = unpack(band)
            local held = { [payment] = count + 1 }
            local calls, messages = talk(result, held)
            assert(held[item] == 1 and held[payment] == 1, 'result ' .. result)
            assert(calls == 'eventTalkStep0 endEvent', calls)
            assert(messages == table.concat({ bahamut.gameMessage.TRADE_ITEM, payment, 1, item, 1, count, 1 }, ' '), messages)
        end
    end)

    it('refuses a short payment with the client refusal', function()
        for _, band in ipairs(bands) do
            local result, item, payment, count = unpack(band)
            local held = { [payment] = count - 1 }
            local calls, messages = talk(result, held)
            assert(held[item] == nil and held[payment] == count - 1, 'result ' .. result)
            assert(calls == 'eventTalkStep0 eventTalkStep0_1 endEvent' and messages == '', calls)
        end
    end)

    it('keeps the payment when the item cannot be added', function()
        local refusals =
        {
            [bahamut.invError.FULL] = tostring(bahamut.gameMessage.INVENTORY_FULL),
            [bahamut.invError.ALREADY_HAS_UNIQUE] = bahamut.gameMessage.UNIQUE_ITEM_LIMIT .. ' 4020010 1',
            [bahamut.invError.SYSTEM_ERROR] = '',
        }
        for status, message in pairs(refusals) do
            local held = { [10011151] = 10 }
            local calls, messages = talk(201, held, status)
            assert(held[10011151] == 10 and held[4020010] == nil)
            assert(calls == 'eventTalkStep0 endEvent' and messages == message, messages)
        end
    end)

    it('ends the talk for every exit result', function()
        for _, result in ipairs({ 4, 7, 8, 13, 300, false }) do
            local calls, messages = talk(result or nil, {})
            assert(calls == 'eventTalkStep0 endEvent' and messages == '', calls)
        end
    end)
end)

describe('Populace Black Marketeer coin trade', function()
    local function trade(rank, seals)
        loadGameTables()

        local company = bahamut.grandCompany.IMMORTAL_FLAMES
        local coin = bahamut.item.COMMEMORATIVE_COIN
        local seal = bahamut.grandCompany.sealItem[company]
        local state = { coins = 1, seals = seals, messages = {} }
        local entity = loadTemplate('PopulaceBlackMarketeer', function(_player, name, _, _, value)
            if name == 'eventSellItemAsk' then
                state.offered = value
                return 2
            end
        end)
        entity.onEventStarted(
            {
                gcCurrent = company,
                gcRankUldah = rank,
                getItemPackage = function(_, location)
                    return
                    {
                        hasItem = function() return state.coins > 0 end,
                        getItemCount = function() return state.seals end,
                        addItem = function(_, id, quantity)
                            assert(id == seal and location == bahamut.inventoryLocation.CURRENCY)
                            state.seals = state.seals + quantity
                            return bahamut.invError.SUCCESS
                        end,
                        removeItem = function(_, id, quantity)
                            assert(id == coin and location == bahamut.inventoryLocation.NORMAL)
                            state.coins = state.coins - quantity
                        end,
                    }
                end,
                sendGameMessage = function(_, _, _, message) state.messages[#state.messages + 1] = message end,
                endEvent = function() end,
            },
            { getActorClassId = function() return bahamut.enpcClass.LALAROON end },
            'talkDefault')

        return state
    end

    it('pays 30000 seals for the coin', function()
        local state = trade(21, 0) -- Sergeant Third Class, 30000 seal cap
        assert(state.offered == 30000 and state.seals == 30000 and state.coins == 0)
        assert(#state.messages == 1 and state.messages[1] == bahamut.gameMessage.TRADE_ITEM)
    end)

    it('keeps the coin when the seals do not fit under the rank cap', function()
        -- One seal too many, a 25000 cap and a 10000 cap.
        for _, case in ipairs({ { 21, 1 }, { 17, 0 }, { 11, 0 } }) do
            local state = trade(case[1], case[2])
            assert(state.coins == 1 and state.seals == case[2], 'rank ' .. case[1])
            assert(#state.messages == 1 and
                state.messages[1] == bahamut.gameMessage.M25_CANNOT_CARRY_ANY_MORE_ITEMS, 'rank ' .. case[1])
        end
    end)
end)

describe('Populace Hamlet Breeder', function()
    it('talks and ends the event', function()
        local actorId = assert(bahamut.test.findActorId(171, 'Adeldreda'), 'no spawn for Adeldreda')
        walkthrough.start({ zoneId = 171 })
            :trigger(actorId, 'talkDefault')
            :expectEventFn('defTalk')
            :advanceEvent(0)
            :expectEnd()
    end)
end)
