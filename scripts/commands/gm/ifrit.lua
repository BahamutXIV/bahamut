-----------------------------------
-- func: ifrit pull | ifrit damage <percent> | ifrit hp <permille> | ifrit move <cyclone|eruption|incinerate|vulcan|plume|sear|hellfire> | ifrit nails | ifrit nailsink <seconds|hold> [reverse] | ifrit nailreset | ifrit nailmode <mode> [quiet] | ifrit nailtiming [<fade s> <remove s>]
-- desc: Steers a running Ifrit fight: pulls him onto the caller, sets the damage he takes and his HP, makes him use a move, and controls the infernal nails. See docs/operations/gm-commands.md.
-----------------------------------

require('instances/quests/The_Bowl_of_Embers/ifrit')

---@type BahamutGmCommand
local commandObject    = {}

commandObject.cmdprops =
{
    permission = 3,
    parameters = 's',
}

local moveList         = 'cyclone|eruption|incinerate|vulcan|plume|sear|hellfire'

local fail             = bahamut.gmCommands.usageReporter('ifrit',
    'pull | damage <percent> | hp <permille> | move <' .. moveList .. '> | nails | nailsink <seconds|hold> [reverse] | nailreset | nailmode <mode> [quiet] | nailtiming [<fade s> <remove s>]')

local moves            =
{
    cyclone = true,
    eruption = true,
    incinerate = true,
    vulcan = true,
    plume = true,
    sear = true,
    hellfire = true,
}

function commandObject.onTrigger(player, argument)
    local verb, value
    if argument ~= nil then
        verb, value = string.match(argument, '^%s*(%S+)%s*(.-)%s*$')
    end

    if verb == 'pull' then
        bahamut.ifrit.requestPull(player.actorId)
    elseif verb == 'damage' then
        local percent = tonumber(value)
        if percent == nil or percent < 0 or percent > 100000 then
            fail(player, 'Damage taken up must be from 0 to 100000 percent' .. bahamut.gmCommands.got(value) .. '.')
            return
        end

        bahamut.ifrit.request({ damageTakenUp = math.floor(percent) })
    elseif verb == 'hp' then
        local permille = tonumber(value)
        if permille == nil or permille < 1 or permille > 1000 then
            fail(player, 'HP per mille must be from 1 to 1000' .. bahamut.gmCommands.got(value) .. '.')
            return
        end

        bahamut.ifrit.request({ hp = math.floor(permille) })
    elseif verb == 'nails' then
        bahamut.ifrit.requestBench({ nails = true })
    elseif verb == 'nailtiming' then
        if value == nil or value == '' then
            bahamut.ifrit.nailTiming = {}
            bahamut.gmCommands.info(player, 'ifrit', 'Nails raised from now use retail timing: fade 5 s after death, gone 3 s after the fade.')
            return
        end

        local fadeText, removeText = string.match(value, '^(%S*)%s*(%S*)$')
        local fade, remove = tonumber(fadeText), tonumber(removeText)
        if fade == nil or remove == nil or fade < 0 or remove < 0 or fade > 60 or remove > 60 then
            fail(player, 'nailtiming takes <fade seconds after death> <remove seconds after the fade>, each from 0 to 60.')
            return
        end

        local fadeMs = math.floor(fade * 1000)
        -- CORPSE_MS counts from the death; 0 there would mean the normal corpse timer.
        bahamut.ifrit.nailTiming = { fadeMs = fadeMs, removeMs = math.max(1, fadeMs + math.floor(remove * 1000)) }
        bahamut.gmCommands.info(player, 'ifrit', string.format('Nails raised from now fade %.2f s after death and go %.2f s after the fade.', fade, remove))
        return
    elseif verb == 'nailmode' then
        local modeText, quiet = string.match(value or '', '^(%S*)%s*(%S*)$')
        local mode = tonumber(modeText)
        if mode == nil or mode < 0 or mode > 255 or mode ~= math.floor(mode) then
            fail(player, 'Mode must be a whole number from 0 to 255, decimal or 0x hex' .. bahamut.gmCommands.got(modeText) .. '.')
            return
        end

        bahamut.ifrit.requestBench({ nailMode = mode, quiet = quiet == 'quiet' })
    elseif verb == 'nailreset' then
        bahamut.ifrit.requestBench({ nailReset = true })
    elseif verb == 'nailsink' then
        local delay, order = string.match(value or '', '^(%S*)%s*(%S*)$')
        local reverse = order == 'reverse'
        if delay == 'hold' then
            bahamut.ifrit.requestBench({ nailSink = false, reverse = reverse })
            bahamut.gmCommands.info(player, 'ifrit', 'Queued for the next fight tick.')
            return
        end

        local seconds = tonumber(delay)
        if seconds == nil or seconds < 0 or seconds > 60 then
            fail(player, 'Seconds must be from 0 to 60' .. bahamut.gmCommands.got(value) .. '.')
            return
        end

        bahamut.ifrit.requestBench({ nailSink = seconds, reverse = reverse })
    elseif verb == 'move' then
        if moves[value] == nil then
            fail(player, value == '' and 'A move is required. Use ' .. moveList .. '.'
                or string.format('Unknown move "%s". Use %s.', value, moveList))
            return
        end

        bahamut.ifrit.request({ move = value })
    else
        fail(player, verb == nil
            and 'A verb is required. Use pull, damage, hp, move, nails, nailsink, nailreset, nailmode, or nailtiming.'
            or string.format('Unknown verb "%s". Use pull, damage, hp, move, nails, nailsink, nailreset, nailmode, or nailtiming.', verb))
        return
    end

    bahamut.gmCommands.info(player, 'ifrit', 'Queued for the next fight tick.')
end

return commandObject
