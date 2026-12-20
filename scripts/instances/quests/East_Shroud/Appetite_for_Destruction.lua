-----------------------------------
-- Content: SimpleContentCom0g601
-- Quest: Appetite for Destruction phase 1
-- Wiki: https://bahamut.miraheze.org/wiki/Appetite_for_Destruction
-- Defeat the campaign enemy formation within thirty minutes.
-- ---------------------------------

local contentName = 'SimpleContentCom0g601'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local dutyLimitSeconds = 30 * 60
local boundaryRadius = 45

-- Population bindings: bahamut:data/zones/east_shroud/mobs.yaml.
local spawnIds =
{
    bahamut.battleNpcSpawn.EAST_SHROUD.DIREMITE_1, -- Diremite.
    bahamut.battleNpcSpawn.EAST_SHROUD.DIREMITE_2, -- Diremite.
    bahamut.battleNpcSpawn.EAST_SHROUD.DIREMITE_3, -- Diremite.
}

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        questRun = starterPlayer:getQuest(bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION),
        done = false,
        ticks = 0,
    }
    content:begin(contentArea, state)
    director:addMember(starterPlayer)
    director:addMember(director)
    state.seen = {}
    if not content:spawnTargets(state, contentArea, director, spawnIds) then
        content:finishRun(state, contentArea, starterPlayer, nil)
        return
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if area == nil then
        return
    end

    local state = content:runOf(area)
    -- An area without a run must not release a newer duty's party or HP lock.
    if state and state.done then
        return
    end

    if content:closeIfOwnerGone(starterPlayer, area) then
        return
    end

    state.ticks = state.ticks + 1
    -- Writes need this hook's fresh handle; a cached handle silently loses them.
    -- The retained questRun handle checks only the entering run's identity.
    local activeQuest = starterPlayer:getQuest(bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION)
    if state.questRun == nil or not state.questRun:isValid() or activeQuest == nil or
        starterPlayer:getCharVar('Quest[' .. bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION .. ']Prog') ~= 20 then
        content:finishRun(state, area, starterPlayer, bahamut.companyFieldPosts.appetiteForDestruction)
        return
    end

    local pos = starterPlayer:getPos()
    if starterPlayer:isDead() or state.ticks >= dutyLimitSeconds or
        (pos[0] - bahamut.companyFieldPosts.appetiteForDestruction.x) ^ 2 + (pos[2] - bahamut.companyFieldPosts.appetiteForDestruction.z) ^ 2 > boundaryRadius ^ 2 then
        content:finishRun(state, area, starterPlayer, not starterPlayer:isDead() and bahamut.companyFieldPosts.appetiteForDestruction or nil)
        return
    end

    local alive = content:mobsById(area:getMobs())

    local remaining = false
    for _, actorId in ipairs(state.targets) do
        if not state.defeated[actorId] then
            local mob = alive[actorId]
            if mob then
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

    if remaining then
        return
    end

    local result = activeQuest:transition(
        {
            milestone = 'battle:won',
            prog = { from = 20, to = 30 },
            journal = { phase = 2 },
            cause = 'immediate',
        })
    if result == 'applied' then
        starterPlayer:setCharVar('Quest[' .. bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION .. ']VictoryNoticePending', 1)
        activeQuest:updateENpcs()
        Quest.getByQuestId(bahamut.quest.grandCompany.twinAdder.APPETITE_FOR_DESTRUCTION):kickNoticeDirector(starterPlayer)
    end

    content:finishRun(state, area, starterPlayer, bahamut.companyFieldPosts.appetiteForDestruction)
end

function content.onAbort(player, area)
    local state = content:runOf(area)
    if state == nil or state.done then
        return
    end

    if not content:closeIfOwnerGone(player, area) then
        content:finishRun(state, area, player, bahamut.companyFieldPosts.appetiteForDestruction)
    end
end

return content
