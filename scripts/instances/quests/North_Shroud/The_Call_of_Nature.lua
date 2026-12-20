-----------------------------------
-- Content: SimpleContentCnj30601
-- Quest: The Call of Nature phase 30, North Shroud
-- Wiki: https://bahamut.miraheze.org/wiki/The_Call_of_Nature
-- Escort Morys past yarzon stalkers and three mosstrooper pairs.
-----------------------------------

local questId = bahamut.quest.class.conjurer.THE_CALL_OF_NATURE
local contentName = 'SimpleContentCnj30601'
-- The thirty-minute budget is counted on one-second content updates.
local dutyLimitSeconds = 30 * 60
-- Origin Y/rotation, endpoint 24 yalms west, 4-yalm arrival, 40-yalm separation and exact 50% HP failure.
local entry = { x = -1067.000, y = 32.000, z = -1765.000, rot = 0.000 }
local goal = { x = -1091.000, z = -1765.000 }
---@type BahamutContentScript
local content = Instance:new(
    {
        name = contentName,
        questActorId = bahamut.actorId.QUEST_MASK + questId,
        retryPhase = 30,
        publicEject = entry,
    })
-- One initial stalker, then three pairs; 3 s engage, 2 s settle, 10 s spawn grace and 5 s resend.
local waves =
{
    { bahamut.battleNpcSpawn.NORTH_SHROUD.YARZON_STALKER_1 },
    { bahamut.battleNpcSpawn.NORTH_SHROUD.FURLINE_MOSSTROOPER_1, bahamut.battleNpcSpawn.NORTH_SHROUD.FURLINE_MOSSTROOPER_2 },
    { bahamut.battleNpcSpawn.NORTH_SHROUD.FURLINE_MOSSTROOPER_3, bahamut.battleNpcSpawn.NORTH_SHROUD.FURLINE_MOSSTROOPER_4 },
    { bahamut.battleNpcSpawn.NORTH_SHROUD.FURLINE_MOSSTROOPER_5, bahamut.battleNpcSpawn.NORTH_SHROUD.FURLINE_MOSSTROOPER_6 },
}

local function spawnWave(state, area, director)
    state.members = {}
    state.waveAt = state.ticks
    state.clearedAt = nil
    for _, id in ipairs(waves[state.wave]) do
        local mob = content:spawnActive(area, id)
        if mob == nil then return false end

        state.members[mob.actorId] = { seen = false, engaged = false }
        director:addMember(mob)
    end

    return true
end

function content.onCreate(player, area, director)
    local state =
    {
        ownerId = player.actorId,
        quest = player:getQuest(questId),
        ticks = 0,
        wave = 1,
        done = false,
    }
    content:begin(area, state)
    director:addMember(player)
    director:addMember(director)
    local morys = content:spawnActive(area, bahamut.battleNpcSpawn.NORTH_SHROUD.MORYS_1)
    if morys == nil then
        content:failRun(state, area, player, true)
        return
    end

    state.morysId = morys.actorId
    director:addMember(morys)
    if not spawnWave(state, area, director) then
        content:failRun(state, area, player, true)
        return
    end

    director:startContentGroup()
end

function content.onUpdate(player, area)
    if area == nil then return end

    local state = content:runOf(area)
    if state == nil or state.done then return end

    if content:closeIfOwnerGone(player, area) then return end

    if not content:questHeld(state) then
        content:failRun(state, area, player, not player:isDead())
        return
    end

    state.ticks = state.ticks + 1
    -- A cancelled victory notice releases the owner after 60 s.
    if state.wonAt ~= nil and state.ticks - state.wonAt >= 60 then
        content:failRun(state, area, player, not player:isDead())
        return
    end

    if state.wonAt ~= nil then
        if state.signalledAt == nil or state.ticks - state.signalledAt >= 5 then
            state.signalledAt = state.ticks
            sendSignal('cnj306EscortComplete')
        end

        return
    end

    if player:isDead() or state.ticks >= dutyLimitSeconds then
        content:failRun(state, area, player, not player:isDead())
        return
    end

    local morys
    for _, ally in ipairs(area:getAllies()) do
        if ally.actorId == state.morysId then morys = ally end
    end

    if morys == nil then
        if state.sawMorys or state.ticks >= 10 then content:failRun(state, area, player, true) end

        return
    end

    if not state.sawMorys then
        content:sendLine(area, bahamut.gameMessage.BOUND_BY_DUTY)
        content:sendLine(area, bahamut.gameMessage.PROTECT_FROM_HARM, morys.actorId)
        state.sawMorys = true
    end

    -- The updating player handle carries no live position; read it from the area roster.
    local owner
    for member in area:getPlayers() do
        if member ~= nil and member.actorId == player.actorId then owner = member end
    end

    if owner == nil then return end

    local dx, dz = owner.positionX - morys.positionX, owner.positionZ - morys.positionZ
    if dx * dx + dz * dz > 40 * 40 or morys:getHP() * 2 <= morys:getMaxHP() then
        content:failRun(state, area, player, true)
        return
    end

    local present = 0
    for _, mob in ipairs(area:getMobs()) do
        local member = state.members[mob.actorId]
        if member ~= nil then
            member.seen = true
            present = present + 1
            if not member.engaged and state.ticks - state.waveAt >= 3 then
                member.engaged = true
                bahamut.ally.engageTarget(mob, morys)
            end
        end
    end

    local allSeen = true
    for _, member in pairs(state.members) do
        allSeen = allSeen and member.seen
    end

    if not allSeen then
        if state.ticks - state.waveAt >= 10 then content:failRun(state, area, player, true) end

        return
    end

    if present > 0 then return end

    -- Morys follows within 5 yalms at 6.8 yalms per update, as in the opening escort.
    if state.wave == 1 then
        local gx, gz = morys.positionX - goal.x, morys.positionZ - goal.z
        if gx * gx + gz * gz > 4 * 4 then
            local distance = math.sqrt(dx * dx + dz * dz)
            if distance > 5 then
                local step = math.min(6.8, distance - 5)
                morys:moveTo(morys.positionX + dx / distance * step, owner.positionY,
                    morys.positionZ + dz / distance * step, math.atan2(dx, dz), 2)
            end

            return
        end
    end

    state.clearedAt = state.clearedAt or state.ticks
    if state.ticks - state.clearedAt < 2 then return end

    if state.wave < #waves then
        state.wave = state.wave + 1
        if not spawnWave(state, area, area:getContentDirector()) then content:failRun(state, area, player, true) end
    else
        state.wonAt = state.ticks
        state.signalledAt = state.ticks
        sendSignal('cnj306EscortComplete')
    end
end

content.onAbort = content:failOnAbortUnlessGone()

return content
