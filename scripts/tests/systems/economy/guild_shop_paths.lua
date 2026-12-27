-----------------------------------
-- Spec: Guild Shop Purchases
-----------------------------------

describe('guild shop purchase', function()
    dofile('scripts/enum/item.lua')
    dofile('scripts/enum/enpc_class.lua')
    dofile('scripts/enum/inventory_location.lua')
    dofile('scripts/enum/inv_error.lua')
    dofile('scripts/enum/message_type.lua')
    dofile('scripts/enum/game_message.lua')

    local function runPurchase(pack, selection, quantity, options)
        options = options or {}
        local record =
        {
            balance = options.balance or 10000,
            granted = 0,
            purchases = {},
            messages = {},
            selections = 0,
            closed = 0,
        }
        local env = setmetatable(
            {
                bahamut =
                {
                    item = bahamut.item,
                    enpcClass = bahamut.enpcClass,
                    inventoryLocation = bahamut.inventoryLocation,
                    invError = bahamut.invError,
                    messageType = bahamut.messageType,
                    gameMessage = bahamut.gameMessage,
                },
                package = { loaded = {} },
                getWorldMaster = function() return 'worldMaster' end,
            }, { __index = _G })
        env._G = env
        local function loadScript(path)
            local chunk = assert(loadfile(path))
            setfenv(chunk, env)
            return chunk()
        end

        local stock = loadScript('scripts/globals/shop.lua')
        env.package.loaded['data/shops'] = loadScript('scripts/data/shops.lua')
        env.getShopItem = stock.shopView(true)
        local currency = bahamut.item.PUGILISTS_GUILD_MARK
        local currencyPackage =
        {
            hasItem = function(_self, itemId, cost)
                assert(itemId == currency, 'the eligibility check must read guild marks')
                return record.balance >= cost
            end,
        }
        local function purchase(location, itemId, count, quality, paidCurrency, cost)
            record.purchases[#record.purchases + 1] =
            { location, itemId, count, quality, paidCurrency, cost }
            if options.full then return bahamut.invError.FULL end

            record.balance = record.balance - cost
            record.granted = record.granted + count
            return bahamut.invError.SUCCESS
        end

        currencyPackage.purchaseItem = function(_self, ...)
            return purchase(bahamut.inventoryLocation.CURRENCY, ...)
        end
        local normalPackage =
        {
            purchaseItem = function(_self, ...)
                return purchase(bahamut.inventoryLocation.NORMAL, ...)
            end,
        }
        local player =
        {
            getItemPackage = function(_self, location)
                assert(location == bahamut.inventoryLocation.CURRENCY or
                    location == bahamut.inventoryLocation.NORMAL)
                return location == bahamut.inventoryLocation.CURRENCY and currencyPackage or normalPackage
            end,
            sendGameMessage = function(_self, _source, _target, message)
                record.messages[#record.messages + 1] = message
            end,
            sendMessage = function() error('valid guild purchases must not report a server error') end,
        }
        env.callClientFunction = function(_player, name, ...)
            if name == 'openShopBuy' then
                local args = { ... }
                assert(args[1] == player and args[2] == pack and args[3] == currency)
            elseif name == 'selectShopBuy' then
                record.selections = record.selections + 1
                if record.selections == 1 then return selection, quantity end

                return 0, 0
            elseif name == 'closeShopBuy' then
                record.closed = record.closed + 1
            else
                error('unexpected guild shop method ' .. name)
            end
        end
        local entity = loadScript('scripts/actor_templates/populace/shop/PopulaceGuildShop.lua')
        entity.processGuildShop(player, pack, currency)
        assert(record.closed == 1, 'every exit must close the shop once')
        return record
    end

    it('settles a one-based materia selection at the catalog mark price', function()
        local record = runPurchase(120, 1, 2)
        local purchase = record.purchases[1]
        assert(#record.purchases == 1 and purchase[1] == bahamut.inventoryLocation.NORMAL and
            purchase[2] == 10100001 and purchase[3] == 2 and purchase[4] == 1 and
            purchase[5] == bahamut.item.PUGILISTS_GUILD_MARK and purchase[6] == 4000,
            'selection 1 in pack 120 must buy two Bloodthirst Materia I for 4000 marks')
        assert(record.balance == 6000 and record.granted == 2 and
            record.messages[1] == bahamut.gameMessage.TRADE_ITEM,
            'the shared purchase helper must settle and report the exchange')
    end)

    it('settles crystals into the currency package', function()
        local record = runPurchase(144, 1, 3)
        local purchase = record.purchases[1]
        assert(#record.purchases == 1 and purchase[1] == bahamut.inventoryLocation.CURRENCY and
            purchase[2] == 1000003 and purchase[3] == 3 and purchase[4] == 1 and purchase[6] == 60,
            'pack 144 must grant three Fire Shards for 60 marks through the currency package')
        assert(record.balance == 9940 and record.granted == 3)
    end)

    it('refuses insufficient marks before requesting native purchase', function()
        local record = runPurchase(120, 1, 2, { balance = 3999 })
        assert(#record.purchases == 0 and record.balance == 3999 and record.granted == 0 and
            record.messages[1] == bahamut.gameMessage.NOT_ENOUGH_GIL,
            'insufficient marks must report the shared refusal without granting or charging')
    end)

    it('reports a full package without charging or granting', function()
        local record = runPurchase(120, 1, 2, { full = true })
        assert(#record.purchases == 1 and record.balance == 10000 and record.granted == 0 and
            record.messages[1] == bahamut.gameMessage.INVENTORY_FULL,
            'native capacity rejection must return through the shared purchase helper')
    end)

    it('closes on zero or nil cancellation without purchase', function()
        for _, selection in ipairs({ 0, false }) do
            local record = runPurchase(120, selection == 0 and 0 or nil, 0)
            assert(#record.purchases == 0 and record.selections == 1)
        end
    end)

    it('refuses invalid selections and quantities before purchase', function()
        local invalid =
        {
            { -1,        1 },
            { 1.5,       1 },
            { '1',       1 },
            { 13,        1 },
            { 1001,      1 },
            { 120001,    1 },
            { 1,         0 },
            { 1,         -1 },
            { 1,         1.5 },
            { 1,         '2' },
            { 1 },
            { 1,         2147484 },
            { 1,         math.huge },
            { math.huge, 1 },
        }
        for _, result in ipairs(invalid) do
            local record = runPurchase(120, result[1], result[2])
            assert(#record.purchases == 0 and record.balance == 10000 and record.granted == 0,
                'malformed input, another pack or a wrapped total must not settle')
        end
    end)

    it('undoes the point allotment once and returns to the menu', function()
        local choices = { 3, 4 }
        local menus = 0
        local resets = 0
        local env = setmetatable(
            {
                bahamut = { item = bahamut.item, enpcClass = bahamut.enpcClass },
                callClientFunction = function(_player, name)
                    if name == 'selectMode' then
                        menus = menus + 1
                        assert(resets == menus - 1, 'the reset must run before the menu returns')
                        return choices[menus]
                    end
                end,
            }, { __index = _G })
        local chunk = assert(loadfile('scripts/actor_templates/populace/shop/PopulaceGuildShop.lua'))
        setfenv(chunk, env)
        chunk().onEventStarted(
            {
                resetBonusPointAllocation = function() resets = resets + 1 end,
                endEvent = function() end,
            },
            { getActorClassId = function() return bahamut.enpcClass.MORUITH end })
        assert(resets == 1 and menus == 2, 'choice 3 must reset once and show the menu again')
    end)

    it('says there is nothing to refund for selector 101 and reopens the menu', function()
        local calls = {}
        local env = setmetatable(
            { bahamut = { item = bahamut.item, enpcClass = bahamut.enpcClass } }, { __index = _G })
        local choices = { 101, 4 }
        env.callClientFunction = function(_player, name, ...)
            calls[#calls + 1] = { name = name, args = { ... }, count = select('#', ...) }
            if name == 'selectMode' then return table.remove(choices, 1) end
        end
        local chunk = assert(loadfile('scripts/actor_templates/populace/shop/PopulaceGuildShop.lua'))
        setfenv(chunk, env)
        local entity = chunk()
        -- Any currency or item access would fail on this player.
        local player = { endEvent = function() end }
        entity.onEventStarted(player,
            { getActorClassId = function() return bahamut.enpcClass.SRAEMHA end })

        local names = {}
        for index, call in ipairs(calls) do names[index] = call.name end

        assert(table.concat(names, ',') == 'welcomeTalk,selectMode,cashbackTalkCommand,selectMode')
        assert(calls[3].count == 10)
        for index = 1, 10 do assert(calls[3].args[index] == 0) end
    end)
end)
