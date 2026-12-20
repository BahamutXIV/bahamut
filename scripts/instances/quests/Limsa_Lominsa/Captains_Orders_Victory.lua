-----------------------------------
-- Content: SimpleContentExc30602
-- Quest: Captain's Orders, phase 70, zone 230
-- Wiki: https://bahamut.miraheze.org/wiki/Captain%27s_Orders
-- Defeat the duty's combatants before the thirty-minute limit.
-----------------------------------

local contentName = 'SimpleContentExc30602'
local questId = bahamut.quest.class.marauder.CAPTAINS_ORDERS
---@type BahamutContentScript
local content = Instance:new(
    {
        name = contentName,
        questActorId = bahamut.actorId.QUEST_MASK + questId,
        retryPhase = 70,
        -- 3 s engage delay, 2 s settle delay, 10 s spawn grace and 5 s signal resend follow class duties.
        -- Origin Y/rotation follow the nearest class duty. X/Z use the quest's entry marker.
        publicEject = { x = -779.1991, y = 7.350, z = 386.500, rot = 0.000 },
    })
-- The 30-minute budget is counted on one-second content updates.
local dutyLimitSeconds = 30 * 60
-- The victory roster uses Moenskaet and one of each named hand.
local roster =
{
    230911, -- Moenskaet the Honorbound
    230912, -- Moenskaet's right hand
    230913, -- Moenskaet's left hand
}

local entryLines =
{
    { bahamut.gameMessage.BOUND_BY_DUTY },
    { bahamut.gameMessage.TIME_REMAINING, 30 },
}

function content.onCreate(player, area, director)
    local state =
    {
        ownerId = player.actorId,
        quest = player:getQuest(questId),
        ticks = 0,
        members = {},
        done = false,
    }
    content:begin(area, state)
    director:addMember(player)
    director:addMember(director)

    for _, id in ipairs(roster) do
        local mob = content:spawnActive(area, id)
        if mob == nil then
            content:failRun(state, area, player, true)
            return
        end

        state.members[mob.actorId] = { seen = false, engaged = false }
        director:addMember(mob)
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
    -- Release an unconsumed victory after 60 s, so a cancelled notice cannot strand the owner.
    if state.wonAt ~= nil and state.ticks - state.wonAt >= 60 then
        content:failRun(state, area, player, not player:isDead())
        return
    end

    local mobs = area:getMobs()
    content:sendEntryLines(state, area, state.ticks, entryLines)

    local present = 0
    for _, mob in ipairs(mobs) do
        local member = state.members[mob.actorId]
        if member ~= nil then
            present = present + 1
            member.seen = true
            if state.wonAt == nil and not member.engaged and state.ticks >= 3 then
                member.engaged = true
                bahamut.ally.engageTarget(mob, player)
            end
        end
    end

    for _, member in pairs(state.members) do
        if not member.seen and state.ticks >= 10 then
            content:failRun(state, area, player, true)
            return
        end
    end

    if state.wonAt == nil and (player:isDead() or state.ticks >= dutyLimitSeconds) then
        content:failRun(state, area, player, not player:isDead())
        return
    end

    if present == 0 then
        local allSeen = true
        for _, member in pairs(state.members) do allSeen = allSeen and member.seen end

        if allSeen then state.wonAt = state.wonAt or state.ticks end
    end

    if state.wonAt ~= nil and state.ticks - state.wonAt >= 2 and
        (state.signalledAt == nil or state.ticks - state.signalledAt >= 5) then
        state.signalledAt = state.ticks
        sendSignal('exc306CrewDefeated')
    end
end

content.onAbort = content:failOnAbortUnlessGone()

return content
