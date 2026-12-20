-----------------------------------
-- TRUST CONTENT MODULE
-----------------------------------
-- Optional module. Setup and behavior are in modules/trust/README.md.
-----------------------------------

bahamut = bahamut or {}

local trust = bahamut.module.new('trust')

-- The module's other Lua files sit beside this one. The host runs scripts from
-- the scripts root or a copy of its layout, so the module directory is derived
-- from package.path.
local function loadSibling(fileName)
    local roots = {}
    for entry in string.gmatch(package.path, '[^;]+') do
        local scriptsRoot = string.match(entry, '^(.*)/%?%.lua$')
        if scriptsRoot then
            roots[#roots + 1] = scriptsRoot .. '/../modules/trust/'
            break
        end
    end

    roots[#roots + 1] = 'modules/trust/'

    local failures = {}
    for _, root in ipairs(roots) do
        local chunk, err = loadfile(root .. fileName)
        if chunk then
            return chunk()
        end

        failures[#failures + 1] = err
    end

    error('trust module: cannot load ' .. fileName .. ': ' .. table.concat(failures, '; '))
end

local rules = loadSibling('trust_rules.lua')
local config = loadSibling('trust_config.lua')
local gear = loadSibling('trust_gear.lua')(rules, loadSibling('trust_gear_data.lua'))
local service = loadSibling('trust_service.lua')(rules, gear, config)

-- The GM command reaches the service through this table.
bahamut.trust = { service = service }

-----------------------------------
-- Recruiters
-----------------------------------

-- Recruiters are populace actors. The service handles their talk and the
-- template handles every other actor.
trust:override('actor_templates/populace/PopulaceStandard', 'onEventStarted', function(player, npc, ...)
    local personaId = rules.recruiterPersona(npc.actorName)
    if personaId then
        service.talk(player, personaId, (...))
        return
    end

    super(player, npc, ...)
end)

-----------------------------------
-- Player hooks
-----------------------------------

trust:override('globals/player', 'onZoneInComplete', function(player)
    super(player)
    service.restore(player)
end)

trust:override('globals/player', 'onClassLevelChanged', function(player)
    super(player)
    service.sync(player)
end)

-----------------------------------
-- Party commands
-----------------------------------

-- Trusts are not world party members, so the world would refuse to oust one.
trust:override('commands/client/PartyKickCommand.lua', 'onEventStarted', function(player, actor, triggerName, name, arg2, arg3, arg4, actorId)
    local target = bahamut.eventActor.idOf(name)
    if target == nil then
        target = bahamut.eventActor.idOf(actorId)
    end

    if service.kick(player, target) then
        player:endEvent()
        return
    end

    super(player, actor, triggerName, name, arg2, arg3, arg4, actorId)
end)

-- A caller who is not the leader and dismissed companions gets no leader-only
-- notice.
trust:override('commands/client/PartyBreakupCommand.lua', 'onEventStarted', function(player, actor, triggerName)
    local hadTrusts = service.dismissAll(player) > 0
    if hadTrusts and not player:isPartyLeader() then
        player:endEvent()
        return
    end

    super(player, actor, triggerName)
end)

trust:override('commands/client/PartyResignCommand.lua', 'onEventStarted', function(player, actor, triggerName)
    service.releaseAll(player)
    super(player, actor, triggerName)
end)

return trust
