-----------------------------------
-- Spec: GM Commands
-----------------------------------

dofile('scripts/enum/message_type.lua')
dofile('scripts/globals/gm_commands.lua')

describe('bahamut.gmCommands', function()
    local function makePlayer()
        local messages = {}
        local player   =
        {
            sendMessage = function(_self, messageType, sender, message)
                table.insert(messages, { messageType, sender, message })
            end,
        }
        return player, messages
    end

    it('sends info on the system channel with the command sender prefix', function()
        local player, messages = makePlayer()
        bahamut.gmCommands.info(player, 'hp', 'Done.')
        assert(#messages == 1)
        assert(messages[1][1] == bahamut.messageType.SYSTEM)
        assert(messages[1][2] == '[hp] ')
        assert(messages[1][3] == 'Done.')
    end)

    it('never sends a control byte back to chat', function()
        local player, messages = makePlayer()
        bahamut.gmCommands.info(player, 'hp', 'bad\2\26value')
        bahamut.gmCommands.error(player, 'hp', 'bad\2value')
        assert(messages[1][3] == 'bad??value' and messages[2][3] == 'bad?value')
    end)

    it('sends a usage error as the reason followed by the usage line', function()
        local player, messages = makePlayer()
        bahamut.gmCommands.usageError(player, 'additem', '<item> [quantity]', 'Unknown item "x".')
        assert(#messages == 2)
        assert(messages[1][1] == bahamut.messageType.SYSTEM_ERROR and messages[2][1] == bahamut.messageType.SYSTEM_ERROR)
        assert(messages[1][2] == '[additem] ' and messages[2][2] == '[additem] ')
        assert(messages[1][3] == 'Unknown item "x".')
        assert(messages[2][3] == 'Usage: !additem <item> [quantity]')
    end)

    it('binds a usage reporter and omits the space for a command without parameters', function()
        local player, messages = makePlayer()
        bahamut.gmCommands.usageReporter('return', '')(player, 'This command takes no arguments.')
        assert(messages[2][3] == 'Usage: !return')
    end)

    it('formats the rejected value for requirement sentences', function()
        assert(bahamut.gmCommands.got(nil) == '')
        assert(bahamut.gmCommands.got(-5) == ' (got -5)')
        assert(bahamut.gmCommands.got(1.5) == ' (got 1.5)')
        assert(bahamut.gmCommands.got('abc') == ' (got "abc")')
    end)

    it('words the shared player-not-found and item label text', function()
        assert(bahamut.gmCommands.playerNotFound('Ghost') == 'Player "Ghost" is not connected in this world.')
        assert(bahamut.gmCommands.itemLabel({ itemId = 5, name = 'Potion' }) == 'Potion (id 5)')
        assert(bahamut.gmCommands.itemLabel({ itemId = 5 }) == 'item 5')
    end)

    it('splits an amount and an optional player name', function()
        local amount, name = bahamut.gmCommands.parseAmountTarget('  50  Some Name ')
        assert(amount == '50' and name == 'Some Name')
        amount, name = bahamut.gmCommands.parseAmountTarget('50')
        assert(amount == '50' and name == nil)
        amount, name = bahamut.gmCommands.parseAmountTarget('   ')
        assert(amount == nil and name == nil)
        amount, name = bahamut.gmCommands.parseAmountTarget(nil)
        assert(amount == nil and name == nil)
    end)

    it('resolves a named player or falls back by target mode', function()
        local named        = { className = 'Player' }
        local cursor       = { className = 'Player' }
        local mob          = { className = 'Mob' }
        local caller       = { getCursorTarget = function() return cursor end }
        local modes        = bahamut.gmCommands.targetMode
        local oldWorld     = _G.getWorldManager
        _G.getWorldManager = function()
            return { getPCInWorld = function(_self, name) return name == 'Ann' and named or nil end }
        end

        assert(bahamut.gmCommands.resolvePlayer(caller, 'Ann', modes.SELF) == named)
        local target, message = bahamut.gmCommands.resolvePlayer(caller, 'Ghost', modes.CURSOR_ACTOR)
        assert(target == nil and message == bahamut.gmCommands.playerNotFound('Ghost'))
        assert(bahamut.gmCommands.resolvePlayer(caller, nil, modes.SELF) == caller)
        assert(bahamut.gmCommands.resolvePlayer(caller, nil, modes.CURSOR_PLAYER) == cursor)

        caller.getCursorTarget = function() return mob end
        assert(bahamut.gmCommands.resolvePlayer(caller, nil, modes.CURSOR_PLAYER) == caller)
        assert(bahamut.gmCommands.resolvePlayer(caller, nil, modes.CURSOR_ACTOR) == mob)

        caller.getCursorTarget = function() return nil end
        assert(bahamut.gmCommands.resolvePlayer(caller, nil, modes.CURSOR_ACTOR) == caller)
        _G.getWorldManager = oldWorld
    end)

    it('keys the same name for apostrophe, space, and underscore spellings', function()
        local nameKey = bahamut.nameKey
        assert(nameKey('Limsa Lominsa') == 'LIMSA_LOMINSA')
        assert(nameKey('Limsa_Lominsa') == 'LIMSA_LOMINSA')
        assert(nameKey("Ul'dah") == 'ULDAH')
        assert(nameKey('  limsa   lominsa	') == 'LIMSA_LOMINSA', 'trim and separator runs')
        assert(nameKey('limsa _ lominsa') == 'LIMSA_LOMINSA', 'mixed separator run')
        assert(nameKey('_limsa_lominsa_') == 'LIMSA_LOMINSA', 'outer separators')
        assert(nameKey('Fire-Crystal') == 'FIRE-CRYSTAL', 'a hyphen is not a separator')
        assert(nameKey('') == '' and nameKey("'") == '', 'empty and apostrophe-only input')
    end)
end)
