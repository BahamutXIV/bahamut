-----------------------------------
-- Content: SimpleContent30010
-- Quest: Sundered Skies phase 5, zone 166
-- Wiki: https://bahamut.miraheze.org/wiki/Sundered_Skies
-- Tutorial skirmish: Yda and Papalymo fight alongside the player against three wolves.
-----------------------------------

local contentName = 'SimpleContent30010'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local openingStoperActorClassId = 1090384

-- Battle npc ids from the zone's spawn catalog.
local allies = { bahamut.battleNpcSpawn.CENTRAL_SHROUD_166.YDA_1, bahamut.battleNpcSpawn.CENTRAL_SHROUD_166.PAPALYMO_1 }
local hostiles =
{
    bahamut.battleNpcSpawn.CENTRAL_SHROUD_166.BLOODTHIRSTY_WOLF_1,
    bahamut.battleNpcSpawn.CENTRAL_SHROUD_166.BLOODTHIRSTY_WOLF_2,
    bahamut.battleNpcSpawn.CENTRAL_SHROUD_166.BLOODTHIRSTY_WOLF_3,
}
local openingStoper = { x = 356.090, y = 3.740, z = -701.620, rot = -1.410 }

function content.onCreate(starterPlayer, contentArea, director)
    local npcs = {}
    for _, id in ipairs(allies) do
        npcs[id] = getWorldManager().spawnBattleNpcById(id, contentArea)
    end

    for _, id in ipairs(hostiles) do
        npcs[id] = getWorldManager().spawnBattleNpcById(id, contentArea)
    end

    local yda, papalymo = npcs[bahamut.battleNpcSpawn.CENTRAL_SHROUD_166.YDA_1], npcs[bahamut.battleNpcSpawn.CENTRAL_SHROUD_166.PAPALYMO_1]
    local mobs = {}
    for _, id in ipairs(hostiles) do
        mobs[#mobs + 1] = npcs[id]
    end

    content:begin(contentArea, { ownerId = starterPlayer.actorId, skirmish = {}, completeSent = false })

    starterPlayer.currentParty:addMember(papalymo.actorId)
    starterPlayer.currentParty:addMember(yda.actorId)
    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    bahamut.ally.applyStoryStats(papalymo)
    bahamut.ally.applyStoryStats(yda)

    contentArea:spawnActor(openingStoperActorClassId, 'Opening_Stoper',
        openingStoper.x, openingStoper.y, openingStoper.z, openingStoper.rot)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(papalymo)
    director:addMember(yda)
    director:addMember(mobs[1])
    director:addMember(mobs[2])
    director:addMember(mobs[3])
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if not state then
        return
    end

    local mobs = area:getMobs() -- live-only (dead filtered out)
    if #mobs == 0 and not state.completeSent then
        state.completeSent = true
        sendSignal(bahamut.instance.outcomes.SimpleContent30010.winSignal)
    end

    bahamut.ally.updateSkirmish(state.skirmish, bahamut.bnpcClass.YDA, area:getPlayers(), mobs, area:getAllies(), area.runElapsedSeconds)
end

return content
