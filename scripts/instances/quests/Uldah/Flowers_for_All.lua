-----------------------------------
-- Content: SimpleContent30079
-- Quest: Flowers for All phase 5, zone 184
-- Wiki: https://bahamut.miraheze.org/wiki/Flowers_for_All
-- Tutorial skirmish: Thancred and Niellefresne fight alongside the player against an escaped goobbue.
-----------------------------------

local contentName = 'SimpleContent30079'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

-- Battle npc ids from the zone's spawn catalog.
local allies = { bahamut.battleNpcSpawn.ULDAH_184.THANCRED_1, bahamut.battleNpcSpawn.ULDAH_184.NIELLE_FRESNE_1 }
local hostiles = { bahamut.battleNpcSpawn.ULDAH_184.ESCAPED_GOOBBUE_1 }

function content.onCreate(starterPlayer, contentArea, director)

    local npcs = {}
    for _, id in ipairs(allies) do
        npcs[id] = getWorldManager().spawnBattleNpcById(id, contentArea)
    end

    for _, id in ipairs(hostiles) do
        npcs[id] = getWorldManager().spawnBattleNpcById(id, contentArea)
    end

    local thancred, niellefresne, mob1 =
        npcs[bahamut.battleNpcSpawn.ULDAH_184.THANCRED_1],
        npcs[bahamut.battleNpcSpawn.ULDAH_184.NIELLE_FRESNE_1],
        npcs[bahamut.battleNpcSpawn.ULDAH_184.ESCAPED_GOOBBUE_1]

    content:begin(contentArea, { ownerId = starterPlayer.actorId, skirmish = {}, completeSent = false })

    -- Ally HP rows require allies in the extended temporary party group.
    starterPlayer.currentParty:addMember(niellefresne.actorId)
    starterPlayer.currentParty:addMember(thancred.actorId)

    starterPlayer:setMod(bahamut.modifier.MINIMUM_HP_LOCK, 1)
    bahamut.ally.applyStoryStats(niellefresne)
    bahamut.ally.applyStoryStats(thancred)

    director:addMember(starterPlayer)
    director:addMember(director)
    director:addMember(niellefresne)
    director:addMember(thancred)
    director:addMember(mob1)

    director:startContentGroup()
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
        sendSignal(bahamut.instance.outcomes.SimpleContent30079.winSignal)
    end

    bahamut.ally.updateSkirmish(state.skirmish, bahamut.bnpcClass.THANCRED, area:getPlayers(), mobs, area:getAllies(), area.runElapsedSeconds)
end

return content
