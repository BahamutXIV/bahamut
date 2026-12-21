-----------------------------------
-- Content: SimpleContentCom0u501
-- Quest: Burning Man phase 0, zone 172
-- Wiki: https://bahamut.miraheze.org/wiki/Burning_Man
-- Defeat four Maelstrom soldiers ambushing the ferry docks in one group
-- (Vi9uSWl11oc, 39DYCIm9NxY, KoMcba0_vf8).
-----------------------------------

local contentName = 'SimpleContentCom0u501'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local questId = bahamut.quest.grandCompany.immortalFlames.BURNING_MAN
local questActorId = bahamut.actorId.QUEST_MASK + questId

-- Content updates run on the 1 s runtime tick (kRuntimeUpdateIntervalMs, src/map/map_engine.cpp).
local tickSeconds = 1.0
local dutyLimitMinutes = 30
local dutyLimitSeconds = dutyLimitMinutes * 60
-- The time line follows the opener by about 3 s (39DYCIm9NxY 5:24-5:27, Vi9uSWl11oc 8:31-8:35).
local timeLineDelaySeconds = 3
local boundaryRadius = 45

-- A server copy, no tracked evidence names the retail docks instance.
local function docksLanding()
    local post = bahamut.companyFieldPosts.burningMan
    return { x = post.x, y = post.y, z = post.z, rot = post.rot, privateAreaType = 6 }
end
-- Past the entry's radius-6 push circle, so a failed run is not re-entered at once.
local failEject = { x = -2178.000, y = 14.134, z = -426.000, rot = -1.571 }

-- Population bindings: bahamut:data/zones/western_thanalan/mobs.yaml.
local spawnIds =
{
    bahamut.battleNpcSpawn.WESTERN_THANALAN.MAELSTROM_MARAUDER_1,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.MAELSTROM_MARAUDER_2,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.MAELSTROM_BRUTE_1,
    bahamut.battleNpcSpawn.WESTERN_THANALAN.MAELSTROM_ARCHER_1,
}

-- The three entry lines share one frame in retail and the videos disagree on their order (Vi9uSWl11oc
-- 8:31 bound first, 39DYCIm9NxY 5:24 Say first); bound -> objective -> Say follows Arms Race. The
-- time line follows a few seconds later. worldMaster row 51003 renders 'Defeat the enemy group!'
-- unless $E8(2) == 1 (xivl-client-data:manifests/tables.json worldMaster.csv row 51003). The Say is
-- com0u5 row 11, which no client event speaks (39DYCIm9NxY 5:24).
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.MAELSTROM_MARAUDER, #spawnIds },
    { bahamut.gameMessage.TIME_REMAINING,         dutyLimitMinutes,                       at = timeLineDelaySeconds },
}

local function runEntryLines(state, area, elapsed)
    local entering = state.entryAt == nil
    content:sendEntryLines(state, area, elapsed, entryLines)
    if entering then
        area:sendGameMessageLocalizedDisplayName(questActorId, bahamut.questText.burningMan.AMBUSH_TAUNT,
            bahamut.messageType.SAY, bahamut.displayName.MAELSTROM_MARAUDER)
    end
end

local function finishDuty(state, area, player, eject)
    content:finishRun(state, area, player)
    if eject == nil then
        return
    end

    if eject.privateAreaType ~= nil then
        getWorldManager():warpToPrivateArea(player, 'PrivateAreaMasterPast', eject.privateAreaType,
            eject.x, eject.y, eject.z, eject.rot)
    else
        getWorldManager():warpToPublicArea(player, eject.x, eject.y, eject.z, eject.rot)
    end
end

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        questRun = starterPlayer:getQuest(questId),
        done = false,
        ticks = 0,
    }
    content:begin(contentArea, state)
    director:addMember(starterPlayer)
    director:addMember(director)
    state.seen = {}
    if not content:spawnTargets(state, contentArea, director, spawnIds) then
        finishDuty(state, contentArea, starterPlayer, nil)
        return
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if area == nil then return end

    local state = content:runOf(area)
    -- An area without a run must not release a newer duty's party or HP lock.
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    state.ticks = state.ticks + 1
    local elapsed = state.ticks * tickSeconds
    -- Writes need this hook's fresh handle; a cached handle silently loses them.
    -- The retained questRun handle checks only the entering run's identity.
    local activeQuest = starterPlayer:getQuest(questId)
    if state.questRun == nil or not state.questRun:isValid() or activeQuest == nil or
        starterPlayer:getCharVar('Quest[' .. questId .. ']Prog') ~= 10 then
        finishDuty(state, area, starterPlayer, failEject)
        return
    end

    -- Calibration, not retail: a knockout releases the duty in place.
    if starterPlayer:isDead() then
        finishDuty(state, area, starterPlayer, nil)
        return
    end

    local pos = starterPlayer:getPos()
    if elapsed >= dutyLimitSeconds or
        (pos[0] - bahamut.companyFieldPosts.burningMan.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.burningMan.z) ^ 2 > boundaryRadius ^ 2 then
        finishDuty(state, area, starterPlayer, failEject)
        return
    end

    runEntryLines(state, area, elapsed)
    content:sendReminders(state, area, elapsed)

    local alive = content:mobsById(area:getMobs())

    local remaining = false
    for _, actorId in ipairs(state.targets) do
        if not state.defeated[actorId] then
            local mob = alive[actorId]
            if mob then
                -- The soldiers are waiting on arrival, so each engages the owner at once.
                if not state.seen[actorId] then
                    state.seen[actorId] = true
                    bahamut.ally.engageTarget(mob, starterPlayer)
                end

                remaining = true
            else
                -- Resolve after the queued spawn; its provisional handle does not survive publication.
                local target = starterPlayer:getActorInInstance(actorId)
                if target and target:getHP() == 0 then
                    -- A kill before the first tick also counts, while removal alone does not.
                    state.defeated[actorId] = true
                else
                    remaining = true
                end
            end
        end
    end

    if remaining then return end

    -- Toast, journal, unbind, then the docks instance (39DYCIm9NxY 6:25-6:29).
    attentionMessage(starterPlayer, bahamut.gameMessage.QUEST_OBJECTIVES_COMPLETE, questId)
    local result = activeQuest:transition(
        {
            milestone = 'battle:won',
            prog = { from = 10, to = 20 },
            journal = { phase = 1 },
            cause = 'immediate',
        })
    if result == 'applied' then
        activeQuest:updateENpcs()
    end

    finishDuty(state, area, starterPlayer, result == 'applied' and docksLanding() or failEject)
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then return end

    if not content:closeIfOwnerGone(player, area) then
        finishDuty(state, area, player, failEject)
    end
end

return content
