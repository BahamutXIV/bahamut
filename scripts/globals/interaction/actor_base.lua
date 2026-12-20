-----------------------------------
-- Actor Base
-- Framework top-level class: Actor owns per-actor CharVar helpers.
-----------------------------------

bahamut = bahamut or {}

if not Container then
    require('globals/interaction/container')
end

if not bahamut.vars then
    require('globals/interaction/vars')
end

Actor = Actor or setmetatable({}, { __index = Container })
Actor.__index = Actor
function Actor.__eq(a1, a2)
    return a1.id == a2.id
end

function Actor:new(varPrefix)
    local obj = {}
    setmetatable(obj, self)
    obj.varPrefix = varPrefix
    obj.id = varPrefix
    return obj
end

function Actor:cleanup(player)
    bahamut.vars.clearVarsWithPrefix(player, self.varPrefix)
end

function Actor:getCharVar(player, name)
    return bahamut.vars.getVar(player, self.varPrefix, name)
end

function Actor:setCharVar(player, name, value, expiry)
    bahamut.vars.setVar(player, self.varPrefix, name, value, expiry)
end

function Actor:incrementCharVar(player, name, delta)
    bahamut.vars.incrementVar(player, self.varPrefix, name, delta)
end

function Actor:setCharVarExpiration(player, name, expiry)
    bahamut.vars.setVarExpiration(player, self.varPrefix, name, expiry)
end

function Actor:getLocalVar(player, name)
    return bahamut.vars.getLocalVar(player, self.varPrefix, name)
end

function Actor:setLocalVar(player, name, value)
    bahamut.vars.setLocalVar(player, self.varPrefix, name, value)
end
