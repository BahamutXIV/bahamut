-----------------------------------
-- Guildleve Directors
-- One client Director class per objective family; behavior is shared.
-----------------------------------

local directors =
{
    PrivateGLBattleDetectNormal = bahamut.guildleve.startInPlace,
    PrivateGLBattleGatherNormal = bahamut.guildleve.startInPlace,
    PrivateGLBattleHuntNormal = bahamut.guildleve.startInPlace,
    PrivateGLBattleOrbNormal = bahamut.guildleve.startInPlace,
    PrivateGLBattleRoundNormal = bahamut.guildleve.startInPlace,
    PrivateGLBattleSurviveNormal = bahamut.guildleve.startInPlace,
    PrivateGLBattleSweepEpicInTime = bahamut.guildleve.startInPlace,
    PrivateGLBattleSweepEscort = bahamut.guildleve.startInPlace,
    PrivateGLBattleSweepNormal = bahamut.guildleve.startInPlace,
    PrivateGLBattleTutorial = bahamut.guildleve.startInPlace,
    PrivateGLHarvestFindPoint = bahamut.guildleve.startInPlace,
}

-- Retail writes startTime with no client event start on the Director, so main starts the run
-- (xivl-captures:studies/regional-guildleve-publisher-contract/derived/timeline.csv,
-- stage director-start-time).
for name, start in pairs(directors) do
    local director = Director:new('Guildleve/' .. name)
    local clientClassPath = '/Director/Guildleve/' .. name

    director.init = function(thisDirector)
        return clientClassPath
    end

    director.main = function(thisDirector)
        local player = thisDirector:getPlayerMembers()[1]
        local actorId = thisDirector.actorId
        wait(3)
        -- The run may have ended or been replaced during the wait.
        local current = player:getGuildleveDirector()
        if current ~= nil and current.actorId == actorId and current.startTime == 0 then
            start(player, current)
        end
    end

    director.onEventStarted = function(player)
        player:endEvent()
    end
end
