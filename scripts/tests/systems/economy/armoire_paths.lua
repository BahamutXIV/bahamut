-----------------------------------
-- Spec: Armoire Paths
-----------------------------------

describe('Armoire production script', function()
    local function run(answers, outcome, ready)
        local calls = { opened = 0, settled = {}, menus = {}, ended = 0, messages = {} }
        local chunk = assert(loadfile('scripts/actor_templates/object/ObjectItemStorage.lua'))
        local env = setmetatable(
            {
                bahamut =
                {
                    invError = { FULL = 1, ALREADY_HAS_UNIQUE = 2 },
                    gameMessage = { INVENTORY_FULL = 10, UNIQUE_ITEM_LIMIT = 11 },
                    messageType = { SYSTEM = 1 },
                },
                getWorldMaster = function() return {} end,
                callClientFunction = function(_player, name, placeholder, category)
                    calls.menus[#calls.menus + 1] = name
                    if name == 'selectStoreItem' or name == 'selectReceiveItem' then
                        assert(placeholder == nil and category == 1, 'widget category arguments changed')
                    end

                    return answers[#calls.menus]
                end,
            }, { __index = _G })
        setfenv(chunk, env)
        local player =
        {
            openArmoire = function()
                calls.opened = calls.opened + 1
                assert(#calls.menus == 0, 'open must precede storageMenu')
                return { success = ready ~= false }
            end,
            endEvent = function() calls.ended = calls.ended + 1 end,
            sendMessage = function() calls.messages[#calls.messages + 1] = 'system' end,
            sendGameMessage = function(_self, _player, _world, message) calls.messages[#calls.messages + 1] = message end,
        }
        for _, method in ipairs({ 'storeArmoireItem', 'retrieveArmoireItem' }) do
            player[method] = function(_self, id)
                calls.settled[#calls.settled + 1] = { method, id }
                return outcome or { success = true }
            end
        end

        chunk().onEventStarted(player, {}, 'talkDefault')
        assert(calls.opened == 1 and calls.ended == 1, 'open and event closure must run once')
        return calls
    end

    it('settles the catalog result through the selected native method', function()
        for mode, method in ipairs({ 'storeArmoireItem', 'retrieveArmoireItem' }) do
            local calls = run({ mode, 1, 8013501 })
            assert(#calls.settled == 1 and calls.settled[1][1] == method and calls.settled[1][2] == 8013501)
            assert(#calls.messages == 0, 'successful settlement should not report refusal')
        end
    end)

    it('closes nil and cancelled menus and widgets without settlement', function()
        for _, answers in ipairs({ {}, { 0 }, { 3 }, { 1 }, { 1, 0 }, { 1, 6 }, { 1, 1 }, { 1, 1, 0 }, { 2, 1 } }) do
            assert(#run(answers).settled == 0, 'cancel must not call settlement')
        end

        local calls = run({ 1, 5, 0 })
        assert(calls.menus[3] == 'storageMenu', 'category 5 must return to the top menu')
    end)

    it('checks readiness and reports native refusals', function()
        local unavailable = run({}, nil, false)
        assert(#unavailable.menus == 0 and #unavailable.settled == 0 and #unavailable.messages == 1)
        for error, message in ipairs({ 10, 11, 'system' }) do
            local calls = run({ 2, 1, 8013501 }, { success = false, inventoryError = error })
            assert(#calls.messages == 1 and calls.messages[1] == message, 'native refusal must be reported')
        end
    end)
end)
