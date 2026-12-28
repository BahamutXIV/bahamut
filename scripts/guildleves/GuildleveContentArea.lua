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

-- Waits for the run's result and settles it, with no client event open.
local function watchRun(player, thisDirector, noticeOpen)
    local guildleve = player:getGuildleveDirector()
    assert(guildleve ~= nil, 'Guildleve area requires its owned Director')
    local id = guildleve.actorId
    local attempt = guildleve.attemptCount
    if noticeOpen then
        player:endEvent()
    end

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
        player:sendGameMessage(getWorldMaster(), bahamut.gameMessage.M50_AETHERIAL_NODE_MATERIALIZES,
            bahamut.messageType.SYSTEM)
        return
    end

    player:getZone():contentFinished()
    guildleve:endDirector()
end

function director.onEventStarted(player, thisDirector, triggerName)
    if triggerName ~= 'noticeEvent' then
        player:endEvent()
        return
    end

    watchRun(player, thisDirector, true)
end

-- A refused notice kick opens no client event.
function director.onNoticeRefused(thisDirector)
    watchRun(thisDirector:getPlayerMembers()[1], thisDirector, false)
end

return director
