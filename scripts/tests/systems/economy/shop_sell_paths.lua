-----------------------------------
-- Spec: Shop Sales
-----------------------------------

describe('shop sale', function()
    dofile('scripts/enum/item.lua')
    dofile('scripts/enum/enpc_class.lua')
    dofile('scripts/enum/inventory_location.lua')
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/enum/game_message.lua')

    local shardId = bahamut.item.FIRE_SHARD
    local swordId = 4030001
    local sellPrices = { [shardId] = 8, [swordId] = 800, [bahamut.item.GIL] = 0, [bahamut.item.CRYSTAL] = 0 }
    local normal = bahamut.inventoryLocation.NORMAL
    local currency = bahamut.inventoryLocation.CURRENCY

    local function newRecord()
        return { calls = {}, quotes = {}, removed = {}, added = {}, ended = 0 }
    end

    -- Each selection is the five selectShopSell results. A cancel follows the last.
    local function newSale(selections, sword)
        local record = newRecord()
        local env = setmetatable(
            {
                bahamut =
                {
                    item = bahamut.item,
                    enpcClass = bahamut.enpcClass,
                    inventoryLocation = bahamut.inventoryLocation,
                    messageType = bahamut.messageType,
                    gameMessage = bahamut.gameMessage,
                },
                package = { loaded = {} },
                getWorldMaster = function() return 'worldMaster' end,
                getItemData = function(itemId) return { sellPrice = sellPrices[itemId] } end,
            }, { __index = _G })
        env._G = env

        local nextSelection = 0
        local modeCalls = 0
        env.callClientFunction = function(_player, name, ...)
            record.calls[#record.calls + 1] = name
            if name == 'selectMode' then
                modeCalls = modeCalls + 1
                return modeCalls == 1 and 2 or -3
            elseif name == 'informSellPrice' then
                record.quotes[#record.quotes + 1] = { ... }
            elseif name == 'selectShopSell' then
                nextSelection = nextSelection + 1
                local selection = selections[nextSelection]
                if selection == nil then
                    return nil, 0, 0, 0, 0
                end

                return unpack(selection, 1, 5)
            end
        end

        local rows =
        {
            [normal] = { sword or { itemId = swordId, quality = 1, quantity = 1 } },
            [currency] =
            {
                { itemId = bahamut.item.GIL,     quality = 1, quantity = 100 },
                { itemId = shardId,              quality = 1, quantity = 20 },
                { itemId = bahamut.item.CRYSTAL, quality = 1, quantity = 3 },
            },
        }
        local packages = {}
        for location, items in pairs(rows) do
            packages[location] =
            {
                getItemAtSlot = function(_self, slot) return items[slot + 1] end,
                removeItemAtSlot = function(_self, slot, quantity)
                    record.removed[#record.removed + 1] = { location, slot, quantity }
                end,
                addItem = function(_self, itemId, quantity)
                    record.added[#record.added + 1] = { location, itemId, quantity }
                end,
            }
        end

        local player =
        {
            getItemPackage = function(_self, location) return assert(packages[location]) end,
            sendGameMessage = function() end,
            endEvent = function() record.ended = record.ended + 1 end,
        }

        local function loadScript(path)
            local chunk = assert(loadfile(path))
            setfenv(chunk, env)
            return chunk()
        end

        loadScript('scripts/globals/shop.lua')
        local salesman = loadScript('scripts/actor_templates/populace/shop/PopulaceShopSalesman.lua')

        return salesman, player, record
    end

    local function runSale(selections, sword)
        local salesman, player, record = newSale(selections, sword)
        local stayed = salesman.openSellMenu(player)

        return record, stayed
    end

    it('opens shop pack 1005 for Hahs Panipahr', function()
        local salesman, player, record = newSale({})
        local modeCalls = 0
        local welcome
        local opened
        getfenv(salesman.onEventStarted).callClientFunction = function(_player, name, ...)
            if name == 'welcomeTalk' then
                welcome = ...
            elseif name == 'selectMode' then
                modeCalls = modeCalls + 1
                return modeCalls == 1 and 1 or -3
            elseif name == 'openShopBuy' then
                opened = select(2, ...)
            elseif name == 'selectShopBuy' then
                return 0
            end
        end
        local npc = { getActorClassId = function() return 1600127 end }

        salesman.onEventStarted(player, npc, 'talkDefault')

        assert(welcome == 281 and opened == 1005)
        assert(record.ended == 1)
    end)

    it('sells a shard from client package 100', function()
        local record, stayed = runSale({ { 'item', 1, 1, 100, 2 }, { 'item', 5, nil, 100, 2 } })

        assert(stayed)
        assert(#record.quotes == 1 and record.quotes[1][1] == 100 and record.quotes[1][2] == 2 and
            record.quotes[1][3] == 8, 'the price reply should echo the client package and row')
        assert(#record.removed == 1 and record.removed[1][1] == currency and record.removed[1][2] == 1 and
            record.removed[1][3] == 5, 'the shards should leave the currency package')
        assert(#record.added == 1 and record.added[1][1] == currency and
            record.added[1][2] == bahamut.item.GIL and record.added[1][3] == 40)
    end)

    it('still sells from the normal inventory under client package 1', function()
        local record = runSale({ { 'item', 1, 1, 1, 1 }, { 'item', 1, nil, 1, 1 } })

        assert(#record.quotes == 1 and record.quotes[1][1] == 1 and record.quotes[1][3] == 800)
        assert(#record.removed == 1 and record.removed[1][1] == normal and record.removed[1][2] == 0)
        assert(#record.added == 1 and record.added[1][3] == 800)
    end)

    it('adds a tenth of the price for each attached materia on equipment', function()
        for _, case in ipairs(
            {
                { quality = 1, materiaCount = 2, price = 960 },
                { quality = 2, materiaCount = 0, price = 880 },
                { quality = 4, materiaCount = 5, price = 1600 },
            }) do
            local sword = { itemId = swordId, quality = case.quality, materiaCount = case.materiaCount, quantity = 1 }
            local record = runSale({ { 'item', 1, 1, 1, 1 }, { 'item', 1, nil, 1, 1 } }, sword)

            assert(record.quotes[1][3] == case.price, 'quoted ' .. tostring(record.quotes[1][3]))
            assert(record.added[1][3] == case.price, 'paid ' .. tostring(record.added[1][3]))
        end
    end)

    it('refuses a sale when the row holds different materia than the quoted one', function()
        local sword = { itemId = swordId, quality = 1, materiaCount = 2, quantity = 1 }
        local salesman, player, record = newSale({ { 'item', 1, 1, 1, 1 }, { 'item', 1, nil, 1, 1 } }, sword)
        setmetatable(record.quotes,
            {
                __newindex = function(quotes, index, quote)
                    rawset(quotes, index, quote)
                    sword.materiaCount = 0
                end,
            })

        salesman.openSellMenu(player)

        assert(#record.quotes == 1 and #record.removed == 0 and #record.added == 0)
    end)

    it('gives gil and unpriced rows no quote and keeps the window open', function()
        for _, slot in ipairs({ 1, 3 }) do
            local record, stayed = runSale({ { 'item', 1, 1, 100, slot }, { 'item', 1, nil, 100, slot } })

            assert(stayed)
            assert(#record.quotes == 0 and #record.removed == 0 and #record.added == 0)
            assert(record.ended == 0)
            assert(record.calls[#record.calls] == 'closeShopSell', 'only the cancel should close the window')
        end
    end)

    it('rejects a confirmation for a row other than the one priced', function()
        for _, case in ipairs(
            {
                { { 'item', 1, 1, 100, 2 }, { 'item', 1, nil, 100, 3 } },
                { { 'item', 1, 1, 1, 1 },   { 'item', 1, nil, 100, 1 } },
            }) do
            local record = runSale(case)

            assert(#record.removed == 0 and #record.added == 0)
        end
    end)

    it('closes the window before ending the event on an empty row or unknown package', function()
        for _, selection in ipairs({ { 'item', 1, 1, 1, 9 }, { 'item', 1, 1, 8, 1 } }) do
            local salesman, player, record = newSale({ selection })
            local npc = { getActorClassId = function() return bahamut.enpcClass.GERRALDIEUX end }

            salesman.onEventStarted(player, npc, 'talkDefault')

            assert(table.concat(record.calls, ',') ==
                'welcomeTalk,selectMode,openShopSell,selectShopSell,closeShopSell,finishTalkTurn',
                table.concat(record.calls, ','))
            assert(record.ended == 1)
            assert(#record.quotes == 0 and #record.removed == 0)
        end
    end)
end)
