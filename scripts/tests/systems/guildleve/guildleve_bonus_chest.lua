-----------------------------------
-- Spec: Guildleve Bonus Chest Interaction
-----------------------------------

dofile('scripts/enum/message_type.lua')

describe('Guildleve bonus chest interaction', function()
    local worldMaster = {}
    local chunk = assert(loadfile('scripts/actor_templates/object/GuildleveBonusTreasureBox.lua'))
    setfenv(chunk, setmetatable(
        {
            getWorldMaster = function() return worldMaster end,
        }, { __index = _G }))
    local chest = chunk()

    it('sends the inventory full game message only for a capacity refusal', function()
        local finished = false
        local messages = 0
        local player = {}
        player.openWorldCoffer = function() error('guildleve chests cannot call openWorldCoffer') end
        player.openGuildleveBonusChest = function() return 1 end
        player.sendGameMessage = function(self, target, sender, message, messageType)
            assert(self == player and target == player and sender == worldMaster)
            assert(message == bahamut.gameMessage.INVENTORY_FULL and message == 60022)
            assert(messageType == bahamut.messageType.SYSTEM)
            messages = messages + 1
        end
        player.endEvent = function() finished = true end
        chest.onEventStarted(player, {}, 'talkDefault')
        assert(messages == 1 and finished)
    end)

    it('silently finishes opened already opened ineligible and busy results', function()
        -- Native results: Opened, AlreadyOpened, NotEligible, Busy.
        for _, result in ipairs({ 0, 2, 3, 4 }) do
            local opened = 0
            local finished = 0
            local messages = 0
            local player =
            {
                openWorldCoffer = function() error('guildleve chests cannot call openWorldCoffer') end,
                openGuildleveBonusChest = function()
                    opened = opened + 1
                    return result
                end,
                sendGameMessage = function()
                    messages = messages + 1
                end,
                endEvent = function()
                    finished = finished + 1
                end,
            }
            chest.onEventStarted(player, {}, 'talkDefault')
            assert(opened == 1 and finished == 1)
            assert(messages == 0)
        end
    end)

    it('does not request a reward for a notice event', function()
        local finished = false
        chest.onEventStarted(
            {
                openGuildleveBonusChest = function()
                    error('notice events cannot open a chest')
                end,
                endEvent = function()
                    finished = true
                end,
            }, {}, 'noticeEvent')
        assert(finished)
    end)
end)
