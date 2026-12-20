-----------------------------------
-- Content: SimpleContent30080
-- Quest: Fade to White phase 27, zone 181
-- Wiki: https://bahamut.miraheze.org/wiki/Fade_to_White
-- Naming scene: the heartbeat reports the player's chosen companion name to the
-- director waiter. No combat.
-----------------------------------

local contentName = 'SimpleContent30080'
---@type BahamutContentScript
local content = Instance:new({ name = contentName })

-- Content updates run on the 1 s status-effect tick (src/map/map_engine.cpp).
local tickSeconds = 1.0

function content.onCreate(starterPlayer, contentArea, director)
    content:begin(contentArea, { ownerId = starterPlayer.actorId, done = false, tickCount = 0, namedAt = nil })

    -- The stored nickname is the client's own placeholder until the naming
    -- talk writes one, so the companion stands here under that name.
    local pathCompanion = contentArea:spawnActor(
        starterPlayer:getSNpcActorClassId(), 'Path_Companion',
        -203.470, 0, -159.578, 1.552, 0, starterPlayer:getSNpcNickname())

    director:addMember(starterPlayer)
    director:addMember(director)
    if pathCompanion ~= nil then
        director:addMember(pathCompanion)
    end

    director:startContentGroup()
end

function content.onUpdate(starterPlayer, area)
    if not area then return end

    local state = content:runOf(area)
    if not state then return end

    state.tickCount = state.tickCount + 1
    local elapsed = state.tickCount * tickSeconds

    local definition = Quest.getByQuestId(bahamut.quest.mainScenario.FADE_TO_WHITE)
    local activeQuest = starterPlayer:getQuest(bahamut.quest.mainScenario.FADE_TO_WHITE)
    if definition == nil or activeQuest == nil then
        return
    end

    if not state.done and definition:getFlag(activeQuest, 'CompanionNamed') then
        state.done = true
    end

    if state.done then
        content:raiseWithResend(state, 'namedAt', 'companionNamed', elapsed)
    end
end

return content
