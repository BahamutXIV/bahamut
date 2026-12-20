-----------------------------------
-- Spec: Guildleve Directors
-----------------------------------

describe('guildleve directors', function()
    local originalDirector
    local originalGuildleve
    local originalWorld
    local created

    before_each(function()
        originalDirector = rawget(_G, 'Director')
        originalGuildleve = bahamut.guildleve
        originalWorld = rawget(_G, 'getWorldMaster')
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
end)
