-----------------------------------
-- Vars
-- CharVar read/write primitives shared by every framework class's per-actor
-- storage.
-----------------------------------

bahamut = bahamut or {}
bahamut.vars = bahamut.vars or {}

function bahamut.vars.getVar(player, prefix, name)
    if not player then
        return 0
    end

    return player:getCharVar(prefix .. name)
end

function bahamut.vars.setVar(player, prefix, name, value, expiry)
    if player then
        player:setCharVar(prefix .. name, value, expiry)
    end
end

function bahamut.vars.incrementVar(player, prefix, name, delta)
    if player then
        player:incrementCharVar(prefix .. name, delta)
    end
end

function bahamut.vars.setVarExpiration(player, prefix, name, expiry)
    if player then
        player:setCharVarExpiration(prefix .. name, expiry)
    end
end

function bahamut.vars.clearVarsWithPrefix(player, prefix)
    if player then
        player:clearVarsWithPrefix(prefix)
    end
end

function bahamut.vars.getLocalVar(player, prefix, name)
    if not player then
        return 0
    end

    return player:getLocalVar(prefix .. name)
end

function bahamut.vars.setLocalVar(player, prefix, name, value)
    if player then
        player:setLocalVar(prefix .. name, value)
    end
end
