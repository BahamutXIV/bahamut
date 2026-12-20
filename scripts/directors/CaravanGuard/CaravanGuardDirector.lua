-----------------------------------
-- Regional chocobo caravan Director
-----------------------------------

require('globals/caravan')

---@type BahamutDirectorEntity
local director = Director:new('CaravanGuard/CaravanGuardDirector')

director.main = function(thisDirector)
    local state = assert(bahamut.caravan.getDirectorRun(thisDirector))
    -- Client fields: xivl-client-scripts:docs/content-director-ui-contracts.md.
    thisDirector:updateCaravan(true, state.finishTime, 0, 1, 1, state.route.x, state.route.y, state.route.z)
end

return director
