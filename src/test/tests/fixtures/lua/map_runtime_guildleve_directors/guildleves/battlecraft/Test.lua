-- Explicit leaf for the real LuaHost Director binding fixture.
-- Resolve the production framework dependencies from the repository root.
package.path = 'scripts/?.lua;' .. package.path
dofile('scripts/globals/guildleve.lua')
dofile('scripts/globals/interaction/director.lua')
Director:new('Guildleve/GuildleveCommon')
local guildleve = Guildleve:new(120)
guildleve.directorClassPath = '/Director/Guildleve/GuildleveCommon'
return guildleve
