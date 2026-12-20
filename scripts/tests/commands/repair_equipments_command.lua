-----------------------------------
-- Spec: Repair Equipments Command
-----------------------------------

describe('RepairEquipmentsCommand', function()
    local path = 'scripts/commands/client/RepairEquipmentsCommand.lua'

    local function loadCommand()
        local chunk, err = loadfile(path)
        assert(chunk, err)
        local env =
        {
            type = type,
            bahamut = { messageType = { SYSTEM_ERROR = 33 } },
        }
        setfenv(chunk, env)
        return chunk()
    end

    local function makePlayer(rec, result)
        return
        {
            repairRequestedEquipment = function()
                rec.calls[#rec.calls + 1] = 'repair'
                return result
            end,
            sendMessage = function(_self, messageType, sender, text)
                rec.calls[#rec.calls + 1] = 'message'
                rec.messages[#rec.messages + 1] = { messageType, sender, text }
            end,
            endEvent = function() rec.calls[#rec.calls + 1] = 'endEvent' end,
        }
    end

    local function run(result)
        local rec = { calls = {}, messages = {} }
        loadCommand().onEventStarted(makePlayer(rec, result), {}, 'commandForced')
        return rec
    end

    it('repairs through the native handler and sends no refusal text', function()
        local rec = run({ applied = true, error = '' })
        assert(#rec.calls == 2, 'a repair should only call the handler and end the event')
        assert(rec.calls[1] == 'repair' and rec.calls[2] == 'endEvent',
            'the handler runs before the event ends')
    end)

    it('reports a vanished requester', function()
        local rec = run({ applied = false, error = 'requester_unavailable' })
        assert(#rec.messages == 1, 'one refusal text is sent')
        assert(rec.messages[1][1] == 33, 'the refusal is a system error')
        assert(rec.messages[1][3] == 'The requester is no longer available.',
            'a vanished requester has its own text')
        assert(rec.calls[#rec.calls] == 'endEvent', 'the event still ends')
    end)

    it('leaves an unconfirmed save to the native pending notice', function()
        local rec = run({ applied = false, error = 'repair_unknown' })
        assert(#rec.messages == 0, 'an unconfirmed save is not reported as a refusal')
        assert(rec.calls[#rec.calls] == 'endEvent', 'the event still ends')
    end)

    it('reports any other refusal as nothing repaired', function()
        for _, code in ipairs({ 'unavailable', 'insufficient_gil', 'full_condition', 'cannot_repair' }) do
            local rec = run({ applied = false, error = code })
            assert(#rec.messages == 1, code .. ' sends one refusal text')
            assert(rec.messages[1][1] == 33, code .. ' is a system error')
            assert(rec.messages[1][3] == 'No requested item could be repaired.',
                code .. ' uses the generic refusal text')
            assert(rec.calls[#rec.calls] == 'endEvent', code .. ' still ends the event')
        end
    end)
end)
