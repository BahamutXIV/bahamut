-----------------------------------
-- Spec: Local Guildleve Publisher Menus
-----------------------------------

dofile('scripts/enum/class_name.lua')
dofile('scripts/enum/message_type.lua')

describe('local Guildleve publisher menus', function()
    local originalCall
    local originalWorldMaster

    before_each(function()
        originalCall = callClientFunction
        originalWorldMaster = getWorldMaster
        getWorldMaster = function() return 'world' end
    end)

    after_each(function()
        callClientFunction = originalCall
        getWorldMaster = originalWorldMaster
    end)

    local function runOffer(retry, refused)
        local offer =
        {
            packId = 8705,
            position = 4,
            guildleveId = 120202,
            generation = '9007199254740993',
            attemptGeneration = retry and '9007199254740995' or '0',
            retry = retry,
            refused = refused,
        }
        local visit = { enabled = true, allowance = 8, bands = { [1] = { [8] = offer } } }
        local calls = {}
        local accepted = 0
        local packs = 0
        local ranks = 0
        local cards = 0
        local player =
        {
            visitLocalGuildlevePublisher = function(_, classId)
                assert(classId == nil or classId == 34)
                return visit
            end,
            acceptLocalGuildlevePublisherOffer = function(_, pack, position, id, generation, attempt, confirmed, paidRetry)
                assert(pack == offer.packId and position == 4 and id == offer.guildleveId)
                assert(generation == offer.generation and attempt == offer.attemptGeneration)
                assert(confirmed == true and paidRetry == retry)
                accepted = accepted + 1
                return { allowance = 7 }
            end,
            endEvent = function(self) self.ended = true end,
            sendGameMessage = function(_, sender, id, channel, value)
                assert(sender == 'world' and channel == bahamut.messageType.SYSTEM)
                calls[#calls + 1] = id .. ':' .. value
            end,
        }
        callClientFunction = function(_, name, ...)
            local args = { ... }
            calls[#calls + 1] = name
            if name == 'talkOfferWelcome' then
                assert(args[1] == player and args[2] == 8)
            elseif name == 'askOfferPack' then
                packs = packs + 1
                return packs == 1 and 6 or nil
            elseif name == 'askOfferRank' then
                ranks = ranks + 1
                return ranks == 1 and 1 or nil
            elseif name == 'askOfferQuest' then
                assert(args[1] == player and args[2] == 2 and #args == 10)
                for slot = 1, 7 do
                    assert(args[slot + 2] == 0)
                end

                cards = cards + 1
                assert(args[10] == (accepted == 0 and offer.guildleveId or 0))
                if cards == 1 then return -1 end

                if cards == 2 then return 1 end

                if cards == 3 then return 8 end

                return nil
            elseif name == 'askRetryRegionalleve' then
                assert(args[1] == offer.guildleveId and args[2] == 8)
                return 1
            end
        end
        dofile('scripts/actor_templates/populace/PopulacePassiveGLPublisher.lua').onEventStarted(player, {})
        assert(player.ended and calls[#calls] == 'finishTalkTurn')
        assert(accepted == (refused and 0 or 1))
        local trace = table.concat(calls, ',')
        if refused then
            assert(not trace:find('50152', 1, true) and not trace:find('50141', 1, true),
                'a refused offer logs nothing')
        else
            assert(trace:find('50152:120202,talkOfferDecide,50141:7', 1, true),
                'the accept is named before the clerk answers, then the allowance')
        end

        local acknowledgements = 0
        local refusals = 0
        for _, name in ipairs(calls) do
            if name == 'talkOfferDecide' then acknowledgements = acknowledgements + 1 end

            if name == 'talkOfferMaxOver' then refusals = refusals + 1 end
        end

        assert(acknowledgements == accepted and refusals == (refused and 1 or 0))
    end

    it('preserves card holes and exact native acceptance identity', function()
        runOffer(false, false)
    end)

    it('forwards the failed generation only after paid Retry confirmation', function()
        runOffer(true, false)
    end)

    it('keeps a refused offer out of the acceptance transaction', function()
        runOffer(false, true)
    end)

    it('closes a disabled publisher without opening offer menus', function()
        local calls = {}
        local player =
        {
            visitLocalGuildlevePublisher = function() return { enabled = false } end,
            endEvent = function(self) self.ended = true end,
        }
        callClientFunction = function(_, name, ...)
            calls[#calls + 1] = name
            if name == 'talkOfferWelcome' then
                local args = { ... }
                assert(args[1] == player and args[2] == 0)
            end
        end
        dofile('scripts/actor_templates/populace/PopulacePassiveGLPublisher.lua').onEventStarted(player, {})
        assert(player.ended and #calls == 3)
        assert(calls[1] == 'talkOfferWelcome' and calls[2] == 'talkOfferMaxOver'
            and calls[3] == 'finishTalkTurn')
    end)

    it('reports a native publisher exception before opening menus', function()
        local detail = 'visitLocalGuildlevePublisher: unregistered allowance update'
        local player =
        {
            visitLocalGuildlevePublisher = function() return nil, detail end,
        }
        callClientFunction = function() error('unexpected client call') end
        local succeeded, message = pcall(function()
            dofile('scripts/actor_templates/populace/PopulacePassiveGLPublisher.lua').onEventStarted(player, {})
        end)
        assert(not succeeded and message:find(detail, 1, true))
    end)
end)
