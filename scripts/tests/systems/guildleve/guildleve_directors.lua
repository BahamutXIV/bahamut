-----------------------------------
-- Spec: Guildleve Directors
-----------------------------------

describe('guildleve directors', function()
    local originalDirector
    local originalGuildleve
    local originalWorld
    local originalData
    local created

    before_each(function()
        originalDirector = rawget(_G, 'Director')
        originalGuildleve = bahamut.guildleve
        originalWorld = rawget(_G, 'getWorldMaster')
        originalData = rawget(_G, 'getGuildleveData')
        created = {}
        bahamut.guildleve = { startInPlace = function() end }
        _G.getWorldMaster = function() return 'world' end
        _G.Director =
        {
            new = function(_self, name)
                local director = { name = name }
                created[name] = director
                return director
            end,
        }
        dofile('scripts/enum/message_type.lua')
        dofile('scripts/globals/events.lua')
        dofile('scripts/guildleves/directors.lua')
    end)

    after_each(function()
        _G.Director = originalDirector
        bahamut.guildleve = originalGuildleve
        _G.getWorldMaster = originalWorld
        _G.getGuildleveData = originalData
    end)

    it('forwards the attention message arguments to the game message and the user data', function()
        local sent = {}
        local player =
        {
            sendGameMessage = function(_self, sender, textId, channel, ...)
                sent.game = { sender, textId, channel, select('#', ...), ... }
            end,
            sendUserData = function(_self, kind, sender, text, textId, ...)
                sent.user = { kind, sender, text, textId, select('#', ...), ... }
            end,
        }

        attentionMessage(player, 50000, 7, 9)

        assert(sent.game ~= nil and sent.game[2] == 50000 and sent.game[4] == 2 and sent.game[5] == 7 and sent.game[6] == 9)
        assert(sent.user ~= nil and sent.user[1] == 'attention' and sent.user[4] == 50000 and
            sent.user[5] == 2 and sent.user[6] == 7 and sent.user[7] == 9)
    end)

    it('opens a field for the Orb Director as it does for the other regional ones', function()
        local started
        bahamut.guildleve.startInPlace = function(player) started = player end
        -- The registrations bind the function they find, so load them again around the stub.
        dofile('scripts/guildleves/directors.lua')
        local leve = { actorId = 7, startTime = 0 }
        local player = { getGuildleveDirector = function() return leve end }
        local own =
        {
            actorId = 7,
            getPlayerMembers = function() return { player } end,
            startGuildleve = function() end,
            syncAllInfo = function() end,
        }
        local run = coroutine.create(created['Guildleve/PrivateGLBattleOrbNormal'].main)
        assert(coroutine.resume(run, own))
        if coroutine.status(run) ~= 'dead' then
            assert(coroutine.resume(run))
        end

        assert(started == player)
    end)

    it('sends the attention message without arguments', function()
        local count
        local player =
        {
            sendGameMessage = function(_self, _sender, _textId, _channel, ...) count = select('#', ...) end,
            sendUserData = function() end,
        }

        attentionMessage(player, 50000)

        assert(count == 0)
    end)

    it('announces the activation with its stars and then the time limit', function()
        _G.getWorldMaster = function() return 'world' end
        dofile('scripts/enum/game_message.lua')
        bahamut.guildleve = nil
        dofile('scripts/enum/guildleve.lua')
        dofile('scripts/globals/guildleve.lua')
        _G.getGuildleveData = function(id)
            assert(id == 12487)
            return { timeLimit = 30 }
        end
        local lines = {}
        local area = { getContentDirector = function() return { startDirector = function() end } end }
        local player =
        {
            sendGameMessage = function(_self, _sender, textId, _channel, ...)
                lines[#lines + 1] = { textId, ... }
            end,
            sendUserData = function() end,
            getZone = function() return { createGuildleveContentArea = function() return area end } end,
            kickEvent = function() end,
        }
        bahamut.guildleve.startInPlace(player,
            {
                guildleveId = 12487,
                selectedDifficulty = 0,
                startGuildleve = function() end,
                syncAllInfo = function() end,
            })

        assert(#lines == 2)
        assert(lines[1][1] == 50022 and lines[1][2] == 12487 and lines[1][3] == 1)
        assert(lines[2][1] == 50026 and lines[2][2] == 30)
    end)

    it('announces the reward node once after the warp point spawns', function()
        dofile('scripts/enum/game_message.lua')
        _G.getWorldMaster = function() return 'world' end
        local originalSignals = bahamut.guildleve
        bahamut.guildleve = { completeSignal = 'complete', timeoutSignal = 'timeout' }
        local order = {}
        local leve = { actorId = 7, attemptCount = 1, isCompleted = true }
        local area =
        {
            spawnActor = function()
                order[#order + 1] = 'spawn'
                return {}
            end,
        }
        local player =
        {
            getGuildleveDirector = function() return leve end,
            endEvent = function() end,
            getZone = function() return { getContentArea = function() return area end } end,
            getPos = function() return { [0] = 0, 0, 0, 0 } end,
            sendGuildleveLine = function(_self, textId) order[#order + 1] = textId end,
        }
        local areaDirector = dofile('scripts/guildleves/GuildleveContentArea.lua')
        local run = coroutine.create(areaDirector.onEventStarted)
        assert(coroutine.resume(run, player, { contentAreaId = 1 }, 'noticeEvent'))
        assert(coroutine.resume(run, 'complete'))
        bahamut.guildleve = originalSignals

        assert(#order == 2 and order[1] == 'spawn' and order[2] == 50029)
    end)
end)
