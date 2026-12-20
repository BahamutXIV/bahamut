-----------------------------------
-- Spec: Private Area Past Exit
-----------------------------------

dofile('scripts/enum/game_message.lua')
dofile('scripts/enum/message_type.lua')

for _, path in ipairs(
    {
        'scripts/actor_templates/object/PrivateAreaPastExit.lua',
        'scripts/zones/Limsa_Lominsa/npcs/PrivateAreaPastExit.lua',
    }) do
    describe('PrivateAreaPastExit ' .. path, function()
        local function trigger(name, area)
            local calls = {}
            local worldMaster = { actorId = 1 }
            local player =
            {
                getPrivateArea = function() return area end,
                sendGameMessage = function(self, target, sender, textId, messageType)
                    assert(target == self and sender == worldMaster)
                    assert(textId == bahamut.gameMessage.LEAVING_INSTANCE)
                    assert(messageType == bahamut.messageType.SYSTEM)
                    calls[#calls + 1] = 'message'
                end,
                endEvent = function() calls[#calls + 1] = 'end' end,
            }
            local worldManager =
            {
                warpToPublicArea = function(_, target, ...)
                    assert(target == player and select('#', ...) == 0,
                        'the existing owner must select the exit destination')
                    calls[#calls + 1] = 'warp'
                end,
            }
            local env =
            {
                bahamut = bahamut,
                getWorldMaster = function() return worldMaster end,
                getWorldManager = function() return worldManager end,
            }
            local chunk = assert(loadfile(path))
            setfenv(chunk, env)
            chunk().onEventStarted(player, {}, name)
            return calls
        end

        it('delegates a private exit to the public-area owner', function()
            local calls = trigger('exit', { name = 'PrivateAreaMasterPast', type = 3 })
            assert(#calls == 2 and calls[1] == 'warp' and calls[2] == 'end')
        end)

        it('only messages and ends on caution', function()
            local calls = trigger('caution', { name = 'PrivateAreaMasterPast', type = 3 })
            assert(#calls == 2 and calls[1] == 'message' and calls[2] == 'end')
        end)

        it('ignores exit in public space', function()
            local calls = trigger('exit', nil)
            assert(#calls == 1 and calls[1] == 'end')
        end)
    end)
end
