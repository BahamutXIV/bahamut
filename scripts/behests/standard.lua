-----------------------------------
-- Standard Behest
-- Rolls the camp's encounter from data/behests.lua, spawns its waves in order,
-- then completes the run.
-----------------------------------

require('globals/behest')

local content = Behest:new { name = 'Behest' }

function content.onCreate(player, area, _director)
    local info = player:getBehestSite()
    local site = info and bahamut.behests.sites[info.wardenClassId]
    if site == nil then
        return
    end

    local run = content:begin(area, { waves = Behest.roll(site, info), wave = 0 })
    if player:spawnBehestWave(run.waves[1]) then
        run.wave = 1
    end
end

-- Native closes the encounter unless this hook spawns another wave or completes.
function content.onWaveCleared(player, area, _director)
    local run = content:runOf(area)
    if run == nil then
        return
    end

    local wave = run.waves[run.wave + 1]
    if wave == nil then
        player:completeBehest()
    elseif player:spawnBehestWave(wave) then
        run.wave = run.wave + 1
    end
end

return content
