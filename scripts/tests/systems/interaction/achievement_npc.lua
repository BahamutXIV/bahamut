-----------------------------------
-- Spec: Achievement NPC
-----------------------------------

describe('achievement NPC talk', function()
    -- Private enums: reloading them globally drops the helpers other specs share.
    local enums = setmetatable({ bahamut = {} }, { __index = _G })
    for _, name in ipairs({ 'grand_company', 'message_type', 'game_message' }) do
        setfenv(assert(loadfile('scripts/enum/' .. name .. '.lua')), enums)()
    end

    local bahamut = enums.bahamut

    -- Runs one conversation and returns the client calls, claims and messages.
    local function talk(classId, unlock, reward, company)
        local log = { calls = {}, claims = 0, unlocks = {}, messages = 0 }
        local chunk = assert(loadfile('scripts/actor_templates/populace/PopulaceAchievement.lua'))
        setfenv(chunk, setmetatable(
            {
                bahamut = bahamut,
                callClientFunction = function(_player, ...) log.calls[#log.calls + 1] = { ... } end,
                getWorldMaster = function() return {} end,
            }, { __index = _G }))
        local player =
        {
            gcCurrent = company or 0,
            unlockAchievementCategory = function(_self, category)
                log.unlocks[#log.unlocks + 1] = category
                return unlock
            end,
            claimAchievementReward = function()
                log.claims = log.claims + 1
                return reward
            end,
            sendGameMessage = function() log.messages = log.messages + 1 end,
            endEvent = function() log.ended = true end,
        }
        chunk().onEventStarted(player, { getActorClassId = function() return classId end }, 'talkDefault')
        assert(log.ended)

        return log
    end

    it('unlocks on the first talk without claiming', function()
        local log = talk(1500270, true)
        assert(log.calls[1][1] == 'eventUnlock' and log.calls[1][2] == 100)
        assert(log.claims == 0)
    end)

    it('shows the granted item', function()
        local log = talk(1500270, false, { achievementId = 107, itemId = 8013401 })
        local call = log.calls[1]
        assert(call[1] == 'eventReward' and call[2] == 107 and call[3] == true)
        assert(call[4] == 8013401 and call[5] == false)
        assert(#log.calls == 1)
    end)

    it('shows the collected title', function()
        local log = talk(1500270, false, { achievementId = 106, titleId = 200 })
        local call = log.calls[1]
        assert(call[1] == 'eventReward' and call[2] == 106 and call[3] == false)
        assert(call[4] == 200 and call[5] == false)
        assert(#log.calls == 1)
    end)

    it('tells a full bag and falls back to the default talk', function()
        local log = talk(1500270, false, false)
        assert(log.messages == 1 and log.calls[1][1] == 'defTalk')
    end)

    it('falls back to the default talk with nothing to claim or a failed unlock', function()
        assert(talk(1500270, false, nil).calls[1][1] == 'defTalk')
        local failed = talk(1500270, nil)
        assert(failed.calls[1][1] == 'defTalk' and failed.claims == 0 and failed.messages == 0)
    end)

    it('admits only the player company to its Grand Company NPC', function()
        local other = talk(1500280, true, nil, bahamut.grandCompany.TWIN_ADDER)
        assert(other.calls[1][1] == 'eventNoGC' and #other.unlocks == 0)
        local own = talk(1500281, true, nil, bahamut.grandCompany.TWIN_ADDER)
        assert(own.calls[1][1] == 'eventUnlock' and own.calls[1][2] == 1500)
    end)
end)
