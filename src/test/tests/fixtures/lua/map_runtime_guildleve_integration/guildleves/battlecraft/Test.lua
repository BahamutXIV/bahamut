-- Explicit leaf for the real LuaHost Director binding fixture.
-- Resolve the production framework dependencies from the repository root.
package.path = 'scripts/?.lua;' .. package.path
dofile('scripts/globals/guildleve.lua')
dofile('scripts/globals/interaction/director.lua')
local director = Director:new('Guildleve/GuildleveCommon')
-- Registered Director dispatch uses these existing fixture hooks.
dofile('src/test/tests/fixtures/lua/map_runtime_guildleve_integration/directors/Guildleve/GuildleveCommon.lua')
director.init = init
director.main = main
local guildleve = Guildleve:new(12487)
guildleve.directorClassPath = '/Director/Guildleve/GuildleveCommon'
-- A placed leve resolves only with a content script.
guildleve.contentScript = 'content/Battlecraft'
return guildleve
