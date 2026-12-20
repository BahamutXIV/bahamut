-----------------------------------
-- Content: SimpleContentPgl30001
-- Quest: Here There Be Pirates phase 30, zone 230
-- Wiki: https://bahamut.miraheze.org/wiki/Here_There_Be_Pirates
-- The Kraken deck: defeat the five deckhands.
-----------------------------------

local contentName = 'SimpleContentPgl30001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.class.pugilist.HERE_THERE_BE_PIRATES
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Failure restores the launch step's journal phase; Prog stays there too.
local retryPhase = 30
-- Calibration, not retail: the foes hold briefly after the bind line.
local engageDelaySeconds = 3
-- Calibration, not retail: the aftermath scene follows the last kill after a short pause.
local settleDelaySeconds = 2

-- Battle npc spawn ids. Allies precede enemies.
local spawnRoster =
{
    { id = bahamut.battleNpcSpawn.LIMSA_LOMINSA_230.KRAKEN_DECKHAND_1 }, -- Kraken Deckhand
    { id = bahamut.battleNpcSpawn.LIMSA_LOMINSA_230.KRAKEN_DECKHAND_2 }, -- Kraken Deckhand
    { id = bahamut.battleNpcSpawn.LIMSA_LOMINSA_230.KRAKEN_DECKHAND_3 }, -- Kraken Deckhand
    { id = bahamut.battleNpcSpawn.LIMSA_LOMINSA_230.KRAKEN_DECKHAND_4 }, -- Kraken Deckhand
    { id = bahamut.battleNpcSpawn.LIMSA_LOMINSA_230.KRAKEN_DECKHAND_5 }, -- Kraken Deckhand
}

-- Mytesyn's post in Limsa Lominsa, where the boarding was entered.
local publicEject = { x = -435.200, y = 40.000, z = 207.070, rot = -1.900 }

-- Calibration, not retail: the sibling duties' bind line.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
}

local failDuty

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        quest = starterPlayer:getQuest(questId),
        tickCount = 0,
        enemyIds = {},
        allyIds = {},
        enemiesSeen = false,
        engaged = {},
        defeatedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    director:addMember(starterPlayer)
    director:addMember(director)
    for _, spawn in ipairs(spawnRoster) do
        local npc = content:spawnActive(contentArea, spawn.id)
        if npc == nil then
            failDuty(state, contentArea, starterPlayer, true)
            return
        end

        if spawn.ally then
            starterPlayer.currentParty:addMember(npc.actorId)
            state.allyIds[#state.allyIds + 1] = npc.actorId
        else
            state.enemyIds[#state.enemyIds + 1] = npc.actorId
        end

        director:addMember(npc)
    end

    director:startContentGroup()
end

-- Knockouts return the player; other failures may eject.
failDuty = function(state, area, player, eject)
    -- The phase write comes before the unbind line; an abandoned run has no phase to restore.
    if content:questHeld(state) then
        area:setQuestPhase(questActorId, retryPhase)
    end

    content:finishRun(state, area, player)
    if eject then
        getWorldManager():changeZone(player, nil, 0, 15, publicEject.x, publicEject.y, publicEject.z, publicEject.rot, bahamut.zone.LIMSA_LOMINSA)
    end
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then
        return
    end

    -- Native abandonment runs no content hook, so a run whose quest is gone closes itself.
    if not content:questHeld(state) then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A knockout releases the duty. Once the win is out, the quest owns the close.
    if state.winSignalledAt == nil and starterPlayer:isDead() then
        failDuty(state, area, starterPlayer, false)
        return
    end

    -- The limit reads only the tick count, so a knockout after the win cannot outlive it.
    if elapsed >= dutyLimitSeconds then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local live = content:selectMobs(area:getMobs(), state.enemyIds)
    if #live > 0 then
        state.enemiesSeen = true
        -- A content mob never aggroes on its own, so each is sent at the player by hand.
        if elapsed >= engageDelaySeconds then
            for _, mob in ipairs(live) do
                if not state.engaged[mob.actorId] then
                    state.engaged[mob.actorId] = true
                    bahamut.ally.engageTarget(mob, starterPlayer)
                end
            end
        end

        return
    end

    -- A spawn not yet applied has never been seen, so it cannot read as a win.
    if not state.enemiesSeen then
        return
    end

    state.defeatedAt = state.defeatedAt or elapsed
    if elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentPgl30001.winSignal, elapsed)
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and state.done then return end

    -- The native abort has already cleared the session's parked waits.
    if content:ownerPresent(player, contentArea) then
        failDuty(state, contentArea, player, true)
    else
        content:finishWithoutOwner(player, contentArea)
    end
end

return content
