-----------------------------------
-- Spec: Retainer Market Paths
-----------------------------------

describe('retainer market selections', function()
    local function runSelection(mode, code, withdrawn, dealError)
        local messages = {}
        local calls = {}
        local replies = {}
        local steps = {}
        local selections = 0
        local item = { actorId = 123, unknown = 0, itemPackage = 0, slot = 2 }
        local player =
        {
            retainerTradeSnapshot = function()
                return { ['r:0:2'] = '9007199254740993' }
            end,
            dealBazaarItem = function(_self, ...)
                calls[#calls + 1] = { ... }
                return { applied = dealError == nil, error = dealError }
            end,
            sendGameMessage = function(_self, _speaker, _actor, message)
                messages[#messages + 1] = message
            end,
        }
        local chunk = assert(loadfile('scripts/globals/retainer.lua'))
        local env =
        {
            type = type,
            tostring = tostring,
            callClientFunction = function(_player, name, step, applied)
                if name == 'eventReturnResult' then
                    replies[#replies + 1] = { step, applied }
                elseif name == 'eventTalkRetainerItemList' and step == 2 then
                    steps[#steps + 1] = step
                    selections = selections + 1
                    if selections == 1 then
                        if code == 22 then
                            return code, withdrawn
                        end

                        -- Normal sale caller order, including the two package operands.
                        return code, item, mode, 1000001, 1, 0, mode == 11 and 1 or 4, 25, 10001006
                    end

                    return 100
                elseif name == 'eventTalkRetainerItemList' then
                    steps[#steps + 1] = step
                end
            end,
        }
        setfenv(chunk, env)
        chunk()
        env.bahamut.gameMessage = bahamut.gameMessage
        env.bahamut.messageType = bahamut.messageType
        env.getWorldMaster = function() return {} end
        env.bahamut.retainer.doBazaar(player, {})
        return calls, replies, item, steps, messages
    end

    it('reads the mint condition row for a damaged listing', function()
        local _, replies, _, _, messages = runSelection(11, 21, nil, 'damaged')
        assert(#replies == 1 and replies[1][2] == false)
        assert(#messages == 1 and messages[1] == bahamut.gameMessage.M25_ITEMS_LESS_THAN_MINT_CONDITION_25115)
    end)

    it('forwards sale quantity and price without converting the selected mode', function()
        for _, mode in ipairs({ 11, 12, 13 }) do
            local calls, replies, item = runSelection(mode, 21)
            assert(#calls == 1)
            assert(calls[1][1] == item and calls[1][2] == mode)
            assert(calls[1][3] == (mode == 11 and 1 or 4) and calls[1][4] == 25)
            assert(calls[1][5] == '9007199254740993', 'the displayed instance must retain its exact identity')
            assert(#replies == 1 and replies[1][1] == 21 and replies[1][2] == true)
        end
    end)

    it('refuses unsupported listing kinds', function()
        for _, selection in ipairs({ { 20, 21 }, { 30, 21 }, { 40, 21 } }) do
            local calls, replies = runSelection(selection[1], selection[2])
            assert(#calls == 0)
            assert(#replies == 1 and replies[1][2] == false)
        end
    end)

    it('replies to native withdrawal outcomes and refreshes the menu', function()
        for _, applied in ipairs({ true, false }) do
            local calls, replies, _, steps = runSelection(0, 22, applied)
            assert(#calls == 0)
            assert(#replies == 1 and replies[1][1] == 22 and replies[1][2] == applied)
            assert(#steps == 4 and steps[1] == 1 and steps[2] == 2 and steps[3] == 2 and steps[4] == 3)
        end
    end)

    it('closes other selections without a result reply', function()
        for _, code in ipairs({ 23, 100 }) do
            local calls, replies, _, steps = runSelection(0, code)
            assert(#calls == 0 and #replies == 0)
            assert(#steps == 3 and steps[1] == 1 and steps[2] == 2 and steps[3] == 3)
        end
    end)

    -- Runs the list menu with one discard selection, then a close.
    local function runDiscard(saved)
        local record = { discards = {}, replies = {}, steps = {} }
        local item = { actorId = 123, unknown = 0, itemPackage = 0, slot = 2 }
        local selections = 0
        local player =
        {
            retainerTradeSnapshot = function()
                return { ['r:0:2'] = '9007199254740993' }
            end,
            discardRetainerItem = function(_self, ...)
                record.discards[#record.discards + 1] = { ... }
                return { transferred = saved, refresh = saved }
            end,
        }
        local chunk = assert(loadfile('scripts/globals/retainer.lua'))
        local env =
        {
            type = type,
            tostring = tostring,
            callClientFunction = function(_player, name, step, applied)
                if name == 'eventReturnResult' then
                    record.replies[#record.replies + 1] = { step, applied }
                    return
                end

                record.steps[#record.steps + 1] = step
                if step == 2 then
                    selections = selections + 1
                    if selections == 1 then
                        return 13, item, 0, 0, 1, 0, 7, 0, 10007005
                    end

                    return 100
                end
            end,
        }
        setfenv(chunk, env)
        chunk()
        env.bahamut.retainer.doBazaar(player, {})
        record.item = item
        return record
    end

    it('discards the selected stack and keeps the list open', function()
        local record = runDiscard(true)
        assert(#record.discards == 1)
        local call = record.discards[1]
        assert(call[1] == record.item and call[2] == 7 and call[3] == '9007199254740993')
        assert(#record.replies == 1 and record.replies[1][1] == 13 and record.replies[1][2] == true)
        assert(#record.steps == 4 and record.steps[3] == 2 and record.steps[4] == 3)
    end)

    it('closes the list when a discard is refused', function()
        local record = runDiscard(false)
        assert(#record.discards == 1)
        assert(#record.replies == 1 and record.replies[1][1] == 13 and record.replies[1][2] == false)
        assert(#record.steps == 3 and record.steps[2] == 2 and record.steps[3] == 3)
    end)

    local function runTrade(opened)
        local steps = {}
        local selections = 0
        local player =
        {
            retainerTradeSnapshot = function()
                return {}
            end,
        }
        local chunk = assert(loadfile('scripts/globals/retainer.lua'))
        local env =
        {
            type = type,
            tostring = tostring,
            callClientFunction = function(_player, name, step)
                if name ~= 'eventTalkRetainerItemTrade' then
                    return
                end

                steps[#steps + 1] = step
                if step == 1 then
                    return opened
                elseif step == 2 then
                    selections = selections + 1
                    return selections == 1 and 1 or 100
                end
            end,
        }
        setfenv(chunk, env)
        chunk()
        env.bahamut.retainer.doItemTrade(player, {})
        return steps
    end

    it('does not poll a trade widget that failed to open', function()
        assert(table.concat(runTrade(0), ',') == '1,3')
    end)

    it('keeps an open trade widget through a result with no item', function()
        assert(table.concat(runTrade(1), ',') == '1,2,2,3')
    end)

    it('stores the bazaar modeling answer and passes it back', function()
        local stored = 0
        local writes = 0
        local modes = {}
        local answer
        local player =
        {
            getRetainerBazaarModeling = function()
                return stored
            end,
            setRetainerBazaarModeling = function(_self, mode)
                stored = mode
                writes = writes + 1
            end,
        }
        local chunk = assert(loadfile('scripts/globals/retainer.lua'))
        local env =
        {
            callClientFunction = function(_player, name, mode)
                assert(name == 'eventTalkRetainerMannequin')
                modes[#modes + 1] = mode
                return answer or mode
            end,
        }
        setfenv(chunk, env)
        chunk()

        local function ask(reply)
            answer = reply
            env.bahamut.retainer.showMannequin(player)
        end

        ask(nil) -- No while off
        assert(writes == 0 and stored == 0)
        ask(1)
        assert(writes == 1 and stored == 1)
        ask(nil) -- No while on returns 1 and writes nothing
        assert(writes == 1 and stored == 1)
        ask(2)
        assert(writes == 2 and stored == 0)
        assert(table.concat(modes, ',') == '0,0,1,1')
    end)
end)
