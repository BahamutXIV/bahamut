-----------------------------------
-- Content: SimpleContentThm30001
-- Quest: Revelry in Rivalry phase 10, zone 128
-- Wiki: https://bahamut.miraheze.org/wiki/Revelry_in_Rivalry
-- The Ignis Fatuus attacks the Bizarre Blacksmith; the player destroys it.
-----------------------------------

local contentName = 'SimpleContentThm30001'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

local thm300QuestActorId = bahamut.actorId.QUEST_MASK + bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY

-- Content updates run on the 1 s status-effect tick (src/map/map_settings.h).
local tickSeconds = 1.0
local dutyLimitSeconds = 30 * 60

-- Failure restores the smith trigger's journal phase; Prog stays at the duty step.
local retryPhase = 10
-- Calibration, not retail: the wisp holds briefly after the entry lines.
local engageDelaySeconds = 3
-- Calibration, not retail: the win follows the last kill after a short pause.
local settleDelaySeconds = 2
-- A spawn that never reaches the roster inside this window fails the duty.
local spawnArrivalGraceSeconds = 10

-- Past the smith trigger's push circle, so a retry is not entered at once.
local publicEject = { x = -494.716, y = 45.882, z = -373.102, rot = 3.142 }

local ignisSpawn = bahamut.battleNpcSpawn.LOWER_LA_NOSCEA.IGNIS_FATUUS_1
local smithSpawn = bahamut.battleNpcSpawn.LOWER_LA_NOSCEA.BIZARRE_BLACKSMITH_1

local failDuty

-- Writes the smith verdict on this run's own quest; false while the definition is unavailable.
local function recordVerdict(state, survived)
    local definition = Quest.getByQuestId(bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY)
    if definition == nil or state.quest == nil then
        return false
    end

    definition:setFlag(state.quest, 'SmithSurvived', survived)
    return true
end

function content.onCreate(starterPlayer, contentArea, director)
    local state =
    {
        ownerId = starterPlayer.actorId,
        done = false,
        quest = starterPlayer:getQuest(bahamut.quest.class.thaumaturge.REVELRY_IN_RIVALRY),
        tickCount = 0,
        members = {},
        engaged = false,
        retargeted = false,
        outcomeSet = false,
        writGiven = false,
        defeatedAt = nil,
        winSignalledAt = nil,
    }
    content:begin(contentArea, state)

    -- A retry starts from a clean verdict on the smith.
    recordVerdict(state, false)

    director:addMember(starterPlayer)
    director:addMember(director)
    local smith = content:spawnMember(state, contentArea, director, smithSpawn, 'smith', 0)
    local ignis = content:spawnMember(state, contentArea, director, ignisSpawn, 'ignis', 0)
    if smith == nil or ignis == nil then
        failDuty(state, contentArea, starterPlayer, true)
        return
    end

    starterPlayer.currentParty:addMember(smith.actorId)
    director:startContentGroup()
end

-- Knockouts return the player; other failures may eject.
failDuty = function(state, area, player, eject)
    -- The phase write comes before the unbind line, the pinned order.
    area:setQuestPhase(thm300QuestActorId, retryPhase)
    content:finishRun(state, area, player, eject and publicEject or nil)
end

-- Calibration, not retail: the sibling duties' bind line, then a one-target objective.
local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.M51_DEFEAT_ENEMY_GROUP, bahamut.displayName.IGNIS_FATUUS, 1 },
}

local function wasSeen(state, key)
    for _, member in pairs(state.members) do
        if member.key == key then
            return member.seen
        end
    end

    return false
end

-- The Writ of Access is a quest proof granted at the wisp's defeat, once.
local function grantWrit(state, player)
    if state.writGiven then
        return
    end

    if bahamut.questItems.has(player, bahamut.item.WRIT_OF_ACCESS) or
        bahamut.questItems.giveKeyItem(player, bahamut.item.WRIT_OF_ACCESS) then
        state.writGiven = true
    end
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if state and state.done then return end

    if content:closeIfOwnerGone(starterPlayer, area) then return end

    if not content:questHeld(state) then
        -- Releases the owner without a phase write, which would land on the replacement run.
        content:finishRun(state, area, starterPlayer, publicEject)
        return
    end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    -- A retail knockout releases the duty. Once the win is out, the quest owns the close.
    if state.winSignalledAt == nil and starterPlayer:isDead() then
        failDuty(state, area, starterPlayer, false)
        return
    end

    -- The limit reads only the tick count: area:getPlayers() skips a dead player, so a
    -- roster check would let a knockout after the win outlive it.
    if elapsed >= dutyLimitSeconds then
        failDuty(state, area, starterPlayer, not starterPlayer:isDead())
        return
    end

    -- Once the win is out the waiter needs no roster, only the resend.
    if state.winSignalledAt ~= nil then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentThm30001.winSignal, elapsed)
        return
    end

    content:sendEntryLines(state, area, elapsed, entryLines)

    local owner = content:firstPlayer(area)
    if owner == nil then
        return
    end

    local live, _, byKey = content:readRoster(state, area:getMobs(), area:getAllies())
    if not content:markArrivals(state, live, elapsed, spawnArrivalGraceSeconds) then
        failDuty(state, area, starterPlayer, true)
        return
    end

    local ignis = byKey.ignis
    local smith = byKey.smith
    if not content:anyPending(state) and ignis ~= nil then
        -- The wisp turns on the smith first, and the smith answers it.
        if not state.engaged and elapsed >= engageDelaySeconds then
            state.engaged = true
            if smith ~= nil then
                bahamut.ally.engageTarget(ignis, smith)
                bahamut.ally.engageTarget(smith, ignis)
            else
                bahamut.ally.engageTarget(ignis, owner)
            end
        end

        -- A lost smith leaves nothing to hold the wisp, so it turns on the player.
        if state.engaged and not state.retargeted and smith == nil then
            state.retargeted = true
            bahamut.ally.engageTarget(ignis, owner)
        end
    end

    if ignis ~= nil or content:anyPending(state) or not wasSeen(state, 'ignis') then
        return
    end

    -- The wisp has been seen and is gone: record the smith verdict, then pay the proof.
    if not state.outcomeSet then
        state.outcomeSet = recordVerdict(state, smith ~= nil)
        if not state.outcomeSet then
            return
        end
    end

    grantWrit(state, starterPlayer)
    if not state.writGiven then
        return
    end

    state.defeatedAt = state.defeatedAt or elapsed
    if elapsed - state.defeatedAt >= settleDelaySeconds then
        content:raiseWithResend(state, 'winSignalledAt', bahamut.instance.outcomes.SimpleContentThm30001.winSignal, elapsed)
    end
end

function content.onAbort(player, contentArea, director)
    local state = content:runOf(contentArea)
    if state and state.done then return end

    -- The native abort has already cleared the session's parked waits.
    -- An owner now in a newer area keeps the session state, so this one finishes on the update path.
    if content:ownerPresent(player, contentArea) then
        if content:questHeld(state) then
            failDuty(state, contentArea, player, true)
        else
            -- Releases the owner without a phase write, which would land on the replacement run.
            content:finishRun(state, contentArea, player, publicEject)
        end
    elseif player:getPrivateArea() == nil then
        content:finishWithoutOwner(player, contentArea)
    end
end

return content
