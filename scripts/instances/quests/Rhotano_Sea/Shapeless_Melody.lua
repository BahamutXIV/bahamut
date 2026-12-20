-----------------------------------
-- Content: SimpleContent30002
-- Quest: Shapeless Melody phase 5, zone 193
-- Wiki: https://bahamut.miraheze.org/wiki/Shapeless_Melody
-- Tutorial skirmish: Stahlmann and Yshtola fight alongside the player against three frenzied aurelia.
-----------------------------------

local contentName = 'SimpleContent30002'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

-- Battle npc ids from the zone's spawn catalog.
local allies = { bahamut.battleNpcSpawn.RHOTANO_SEA_193.STHALMANN_1, bahamut.battleNpcSpawn.RHOTANO_SEA_193.YSHTOLA_1 }
local hostiles =
{
    bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_1,
    bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_2,
    bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_3,
}

function content.onCreate(starterPlayer, contentArea, director)

    local npcs = {}
    for _, id in ipairs(allies) do
        npcs[id] = getWorldManager().spawnBattleNpcById(id, contentArea)
    end

    for _, id in ipairs(hostiles) do
        npcs[id] = getWorldManager().spawnBattleNpcById(id, contentArea)
    end

    local stahlmann, yshtola = npcs[bahamut.battleNpcSpawn.RHOTANO_SEA_193.STHALMANN_1], npcs[bahamut.battleNpcSpawn.RHOTANO_SEA_193.YSHTOLA_1]
    local mob1, mob2, mob3 =
        npcs[bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_1],
        npcs[bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_2],
        npcs[bahamut.battleNpcSpawn.RHOTANO_SEA_193.FRENZIED_AURELIA_3]

    content:begin(contentArea, { ownerId = starterPlayer.actorId, skirmish = {}, completeSent = false })

    -- Ally HP rows require allies in the extended temporary party group.
    starterPlayer.currentParty:addMember(yshtola.actorId)
    starterPlayer.currentParty:addMember(stahlmann.actorId)

    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    bahamut.ally.applyStoryStats(yshtola)
    bahamut.ally.applyStoryStats(stahlmann)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(yshtola)
    director:addMember(stahlmann)
    director:addMember(mob1)
    director:addMember(mob2)
    director:addMember(mob3)

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if not state then
        return
    end

    local mobs = area:getMobs()
    if #mobs == 0 and not state.completeSent then
        state.completeSent = true
        sendSignal(bahamut.instance.outcomes.SimpleContent30002.winSignal)
    end

    bahamut.ally.updateSkirmish(state.skirmish, bahamut.bnpcClass.STAHLMANN, area:getPlayers(), mobs, area:getAllies(), area.runElapsedSeconds)
end

return content
