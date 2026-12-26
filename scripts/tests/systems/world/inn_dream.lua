-----------------------------------
-- Spec: Inn dreams
-----------------------------------

describe('inn dream scenes', function()
    local commandObject

    setup(function()
        dofile('scripts/enum/inventory_location.lua')
        dofile('scripts/enum/item.lua')
        dofile('scripts/enum/quest.lua')
        dofile('scripts/enum/zone.lua')
        dofile('scripts/globals/inn_dream.lua')
        commandObject = dofile('scripts/commands/client/LoginEventCommand.lua')
    end)

    local rooms = { limsa = { -160, -160 }, gridania = { 160, 160 }, uldah = { 0, 0 } }

    local function mkPlayer(room, held, ago)
        local vars = { InnBedLogoutAt = ago and (os.time() - ago) or 0 }
        local player = { added = {}, dream = nil, held = held }
        player.getCharVar = function(_self, name) return vars[name] or 0 end
        player.setCharVar = function(_self, name, value) vars[name] = value end
        player.getZoneId = function() return bahamut.zone.INN_ROOM end
        player.getPos = function() return { [0] = rooms[room][1], [1] = 0, [2] = rooms[room][2], [3] = 0 } end
        player.getItemPackage = function()
            return { hasItem = function(_self, id) return player.held[id] == true end }
        end
        player.setLoginDream = function(_self, code) player.dream = code end
        player.addQuest = function(_self, id) table.insert(player.added, id) end
        player.endEvent = function() end
        return player
    end

    local function withOffers(open, body)
        local realGet = Quest.getByQuestId
        Quest.getByQuestId = function(id)
            return { canAcceptQuest = function() return open[id] == true end }
        end
        local ok, err = pcall(body)
        Quest.getByQuestId = realGet
        assert(ok, err)
    end

    it('plays the town scene half an hour after a bed logout, once', function()
        local side = bahamut.quest.side
        withOffers({ [side.PRIVATE_EYES] = true }, function()
            local poster = { [bahamut.item.WANTED_GAUWYN_THE_GANNET] = true }
            local early = mkPlayer('limsa', poster, 60)
            bahamut.innDream.onLogin(early)
            assert(early.dream == nil)

            local rested = mkPlayer('limsa', poster, 1800)
            bahamut.innDream.onLogin(rested)
            assert(rested.dream == 1)
            rested.dream = nil
            bahamut.innDream.onLogin(rested)
            assert(rested.dream == nil)

            local elsewhere = mkPlayer('gridania', poster, 1800)
            bahamut.innDream.onLogin(elsewhere)
            assert(elsewhere.dream == nil)
        end)
    end)

    it('plays the memorandum scene at any inn', function()
        local side = bahamut.quest.side
        withOffers({ [side.PROPHECY_INSPECTION] = true }, function()
            local player = mkPlayer('uldah', { [bahamut.item.UNSEALED_MEMORANDUM] = true }, 3600)
            bahamut.innDream.onLogin(player)
            assert(player.dream == 2)
        end)
    end)

    it('adds the quest of the inn town and warps out either way', function()
        local side = bahamut.quest.side
        local warps = {}
        local realWarp = commandObject.warpOutOfInn
        commandObject.warpOutOfInn = function(_player, innCode) table.insert(warps, innCode) end
        withOffers({ [side.PRIVATE_EYES] = true, [side.IN_PLAIN_SIGHT] = true }, function()
            for innCode = 1, 3 do
                local player = mkPlayer('uldah', {}, nil)
                commandObject.onEventStarted(player, nil, '', 1, innCode)
                local expected = ({ side.PRIVATE_EYES, side.IN_PLAIN_SIGHT })[innCode]
                assert(player.added[1] == expected)
            end
        end)
        commandObject.warpOutOfInn = realWarp
        assert(#warps == 3)
    end)
end)
