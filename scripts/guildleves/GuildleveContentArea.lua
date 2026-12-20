-----------------------------------
-- Guildleve field Director
-- Owns the in-zone run. Native spawn picks its client class.
-----------------------------------

-- Actor class of /Chara/Npc/Object/GuildleveWarpPoint, which has its own
-- template in actor_templates/object/.
local WARP_POINT_CLASS_ID = 1200040

local director = Director:new('Guildleve/GuildleveContentArea')

function director.main(thisDirector)
end

function director.onEventStarted(player, thisDirector, triggerName)
    if triggerName ~= 'noticeEvent' then
        player:endEvent()
        return
    end

    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil, 'Guildleve area requires its owned Director')
    local id = guildleve.actorId
    local attempt = guildleve.attemptCount
    player:endEvent()
    local signal = waitForSignalOr(bahamut.guildleve.completeSignal, bahamut.guildleve.timeoutSignal)
    guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil and guildleve.actorId == id and guildleve.attemptCount == attempt,
        'Guildleve result belongs to another attempt')
    assert((signal == bahamut.guildleve.completeSignal and guildleve.isCompleted) or
        (signal == bahamut.guildleve.timeoutSignal and guildleve.isFailed), 'Guildleve result is not saved')
    if signal == bahamut.guildleve.completeSignal then
        local area = player:getZone():getContentArea(thisDirector.contentAreaId)
        assert(area ~= nil, 'Guildleve reward requires its owned area')
        local position = player:getPos()
        assert(area:spawnActor(WARP_POINT_CLASS_ID, 'GuildleveWarpPoint',
                position[0], position[1], position[2], position[3]) ~= nil,
            'Guildleve reward point failed to spawn')
        return
    end

    player:getZone():contentFinished()
    guildleve:endDirector()
end

return director
